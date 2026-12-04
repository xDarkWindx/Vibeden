# Estudo do caminho crítico do Ocarina

O que vale são as seções 9 (estudo 3: as capturas que faltam) e 10 (o programa estrutural, 2026-11-26), com o marco
do Ocarina a ~60 FPS embaixo da sacada. Os estudos 1 (seções 1 a 7) e 2 (seção 8, passo travado e plano SL) e as
hipóteses de partida do estudo 3 (9.3 de 2026-11-25) estão no registro `history/critical-path-study-record.md`.

| Item | Estado | Onde |
| --- | --- | --- |
| CP-0 a CP-5 | estudo 1: `encerrado`; os Blocos Críticos 1 a 4 saíram dele e foram medidos (`draw-path-plan.md` 32.115) | registro, 1 a 7 |
| CP-7 | estudo 2: passo travado entre Frente e Trás e o plano SL; resolvido em outra forma pela base nova (`draw-path-plan.md` 32.190 a 32.201) | registro, 8 |
| CP-8 | estudo 3: capturas de E0 (Ocarina e FE em `a8e735fa`); `encerrado` para decisão de ordem | 9.4, 9.5 |
| CP-9 | programa estrutural, fases E1 a E5; `aberto`; ordem revista (`E2` #1, `E5 enxuto` #2; `E3`/`E4` pausados por teto `0,0 ms`) em `plan.md` 1 | 10 |
| Sonda de E4 (`diag_ceiling`) | `encerrado`; teto medido `0,0 ms` Ocarina / `−0,4 ms` FE (`10.24`) | 10.10, 10.24 |
| E1 Parte B | `encerrado`; aprovado em `10.11` e conferido em 6 partidas (`[Policy]` com 25 políticas, `10.24`) | 10.11, 10.24 |
| E1 Parte A | `aprovado`; último bloqueio fechado no diff. Conferência nos logs das partidas normais segue no Windows | 10.36, 10.41, 10.43 |
| E2 (equilíbrio `GPUBack` ↔ `GPURender`) | `E2-1` medido sem ganho (`10.39`, `10.52`) e apagado (`10.55`); `E2-2` no codador (`10.40`); `E2-3` medido sem ganho (`10.52`) e apagado (`10.55`) | 10.37, 10.39, 10.40, 10.48, 10.51, 10.52, 10.55 |
| Spans de draw por thread | `aprovado`; os dois grupos aparecem no log do Windows em 10.99 | 10.95, 10.96, 10.99, 10.105 |
| D1 (integridade das cópias da GPU) | D1-B1 `aprovado` no diff. Faltam integridade e custo no Windows | 10.222, 10.224, 10.225 |
| Páginas voláteis de buffer | `em desenho`; limite de 16 ms removeu a queda grande, sem ganho frente ao controle histórico | 10.111 a 10.113, 10.115, 10.116 |
| Desserialização (RFC externa) | D1-B1, DMA e QMD aprovados no diff com validação integrada pendente. | 10.193–10.225 |

## 9. Estudo 3 (2026-11-25): o quadro da base nova de cima para baixo, antes do próximo corte (CP-8)

**Por quê.** De 32.204 a 32.212 os cortes de 0,5 a 1 ms escolhidos por perfil de uma thread empataram (`render_catch_ups`,
`grouped_storage`, `uniform_page_memo`, `keep`); os que renderam (`nrte` −7,4 ms, `inline_upload_runs` −2,2) mudaram a
forma do trabalho, não um ponto dele. Este estudo escolhe pela forma: como o quadro se reparte entre as threads, quem
espera quem, e o que as referências fazem diferente na mesma cena. Desde 2026-11-26 ele não trava o programa (10): as
capturas dão o peso de cada fase, a base de medida e a linha de corte de E2.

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
- Quem espera em `buffer_cache.mutex` (trás, núcleo do jogo da cadeia, frente) e quanto: o peso de E5 e a base para medi-lo.

### 9.3 Hipóteses (2026-11-26, com o grau)

| # | Hipótese | Grau e o que sustenta | O que pesa contra ou falta |
| --- | --- | --- | --- |
| H1 | A trás é o muro do Ocarina e a render tem folga: equilibrar as duas tira ~5 a 7 ms do quadro | trás 91,5% ocupada, render 61% ociosa, anel com marca d'água 63 de 64 (medido, `171146`); `TryPostDraw` toma `buffer_cache.mutex` três vezes (verificado, `vk_rasterizer.cpp` 1966, 2020 e 2030); `TryPostDraw` 37,7% da trás (medido, captura `b926b3c`, leitura do Neon) | o tamanho é hipótese: somamos ~36 ms de trás mais render contra ~39 do Fritchii v6.0, mas em cenas diferentes (sacada contra embaixo dela); trabalho passado à render pode alongar os 3.448 catch-ups/s |
| H2 | A trava do cache de buffers e as árvores de intervalos atrasam o quadro | 400 ms/s de espera no Ocarina, 854,6 ms/s só em `OnCPUWrite` no FE da praça (medido, `171146` e `133134`); o espelho sem trava cobre só escrita segurada (verificado, `vk_rasterizer.cpp` 4150, `held_write_answer=mirror`). As 1.537 armas/s derrubam áreas de leitura 1.242 vezes/s e mandam os núcleos a `GetFlushArea`, que toma as travas de texturas e de buffers e conta em `other` (medido, `171146`; verificado, `vk_rasterizer.cpp` 3735 a 3755) | não se sabe quem da cadeia espera: E0 mede |
| H3 | Leitura de volta: as cópias adiantadas e os ~2.500 submits/s pesam na trás e no worker | Ocarina: 1.923 cópias/s, 123 MiB/s, 2.501 submits/s; FE: 1.601 cópias/s e 25 leituras/s contadas (medido). No Ocarina as cópias servem: `nrta` 37,9 contra `nrte` 35,0 ms (32.189) | **o contador `landed before` (1.746/s) é teto, não leituras servidas:** soma toda leitura cuja área guardada cruza bytes pousados, lidos ou não (verificado, `buffer_cache.h` 876 a 886); com `trap-async` o jogo lia 118/s páginas escritas pela GPU (32.189). O custo na trás não está separado |
| H4 | O corte de lista põe frente e trás em fila: a frente espera a trás em toda entrada com bit de sync | Ocarina 1.257 esperas/s (149 ms/s) e 114 drenos de lista escrita pela GPU (145 ms/s); **FE 495 esperas/s (442 ms/s) com nenhuma página de lista escrita pela GPU** (medido, `133134`); a espera independe de haver escrita (verificado, `dma_pusher.cpp` 197 a 215) | no Ocarina a trás é o muro e a fila some em parte quando ela acelerar; no FE da praça ela é a cadeia hoje |
| H5 | Ciclo de vida implícito: os três defeitos de 32.209 a 32.213 têm a mesma raiz (sem fases ordenadas de parada) | os três vistos em dump; quatro ganchos globais (`draw_thread_hook`, `stream_write_hook`, `front_drain_hook`, `flush_carried_hook`) (verificado) | as correções pontuais seguram hoje; o contrato em fases é desenho próprio |
| H6 | O núcleo 0 do jogo (87%) vira o muro quando a trás cair | 87% no Ocarina; 1,39 milhão de leituras lentas/s em páginas em cache que a GPU não escreveu (15/s escritas), uma para cada leitura de relógio (1,35 milhão/s); nos núcleos 1 a 5, ~192 mil/s (medido, `171146`). No perfil, o relógio é 3,4% e a leitura lenta 8,3% do núcleo 0 (medido, captura `b926b3c`, leitura do revisor) | o par 1 para 1 sugere um laço de espera, que não encurta o quadro se ficar mais rápido (hipótese); a proteção seletiva de E5 tira as leituras lentas do caminho de callback de qualquer forma |

### 9.4 Relato: a parte sem admin de E0 (testador, 2026-11-26; build `580cb899`, `Release`; logs `67ee718`, num zip: `2026-11-26/vibeden-logs-20261126-072717.zip`)

Só o Vibeden (as capturas e as referências são da parte do usuário, 9.1). Uma `medio` de 60 s por braço, na mesma
sessão, pela rota (`ocarina-under-balcony`, `fe-plaza`, com 65 s parado); janela de 60 s, do `quit` menos 61 ao `quit`
menos 1; linhas, média das 15 da janela. Nenhum comando dentro da janela; todas fecharam sem travar.

| Partida | Log | Quadro | `1% low` | `>40 ms/min` | Draws/quadro | Imagem |
| --- | --- | --- | --- | --- | --- | --- |
| Ocarina, padrão | `070648` | 30,5 ms (32,8 FPS) | 26,1 | 3 | 21 | certa |
| Ocarina, `diag_skip=draws` | `071306` | 29,2 ms (34,3 FPS) | 29,4 | 1 | 1.986 | preta (de propósito) |
| FE na praça, padrão | `071550` | 36,9 ms (27,1 FPS) | 22,8 | 379 | 9 | certa |
| FE na praça, `gpu_written_lists=off` | `071748` | 36,9 ms (27,1 FPS) | 22,9 | 335 | 9 | certa, igual |

**Linha `Threads:`** (a thread mais ocupada de cada grupo, % da janela; trabalho, e o giro entre parênteses):

| Partida | front | back | render | worker | fence | game |
| --- | --- | --- | --- | --- | --- | --- |
| Ocarina, padrão | 46,7 (+16,4) | 80,2 (+8,6) | 38,6 (+36,0) | 45,6 | 3,3 | 88,6 |
| Ocarina, `diag_skip=draws` | 54,9 (+12,6) | 78,1 (+12,7) | 5,5 (+63,2) | 15,5 | 2,8 | 96,6 |
| FE, padrão | 41,7 (+5,4) | 70,6 (+7,8) | 28,0 (+39,1) | 31,8 | 0,3 | 66,4 |
| FE, `gpu_written_lists=off` | 41,6 (+6,7) | 69,0 (+8,6) | 28,5 (+37,6) | 31,6 | 0,3 | 65,2 |

- **Linha `Back thread`:** Ocarina padrão 690 draws/s, ocupada 91,2%, `other busy` 75,9%, `inline upload` 3,5%; com
  `diag_skip=draws`, ocupada 84,9%, `prepare draw` 0%, `other busy` 70,0%; FE 254 e 255 draws/s, ocupada 81,0% e 79,6%,
  `prepare draw` 92 e 90 us/draw. `Finish` da trás: Ocarina 0,04/s, com `diag_skip` 0,95/s, FE 27,1/s nos dois (14,8 e
  14,9 ms/s, todo dentro da trava do draw).
- **Contador do D1 (`windows-pending.md`), `landings over held CPU writes` no fim da linha `Read back wait`: não deu 0.**
  No Ocarina padrão, 0 nos 6 primeiros relatórios (antes da cena) e depois de 21 a 88 por relatório (7 a 67 KB); 45
  (82.936 bytes) no último da janela. Com `diag_skip=draws`, 46 (676.508 bytes); no FE, 53 (13.592 bytes) e 50 (5.656
  bytes) com `gpu_written_lists=off`.
- **Ressalvas:** uma partida por braço. Duas tentativas do FE não chegaram à praça (logs `070901` e `071052`): neste
  build o boot passa uma tela preta a ~30 FPS antes do título, o `wait_stable` da rota a tomou pelo título e os A se
  perderam; as partidas valem as refeitas, que esperaram o título pelo print (tela deixa de ser preta) e seguiram a rota.
  A rota do FE precisa desse passo (`debug-server.md`).

### 9.5 Leitura das capturas com admin de E0 (planejador + Neon, 2026-11-26; `a8e735fa`, padrão, `play`; `docs/logs/2026-11-26-e0-a8e735f/`)

Uma captura de cada (perfil de CPU de 10,67 s / 10,47 s e ETL de 2,32 s / 2,04 s), Ocarina embaixo da sacada e FE na
praça, nosso build; Fritchii e Lichii não foram refeitos (o ETL do Fritchii v6.2 já dá a divisão dele, `findings.md`).
**O que pesa nos dois jogos é o mesmo problema estrutural (medido, `ms/s` de 1 núcleo):**

| Componente (`GPUBack` / `GPURender` / ETL, `ms/s`) | Ocarina | FE |
| --- | --- | --- |
| `GPUBack` na CPU / em espera (ETL) | `852` / `143` | `776` / `214` |
| `GPU` (frente) esperando `GPUBack` (ETL) | `365` | `431` |
| `GPURender` trabalho útil / ociosa (`Channel::Loop` + espera) | `305` / `~676` (~68%) | `260` / `~668` (~67%) |
| `GPUBack` → `Draw` → `TryPostDraw` (total) | `369,6` (44%) | `307,0` (40%) |
| ↳ `ConfigureSplitImpl` (`EHalf`, metade de buffers) | `204,5` (`BindHostStageBuffers` `60,7`, `BindHostGraphicsUniformBuffer` `43,0`) | `161,1` (`BindHostStageBuffers` `31,5`, `UpdateGraphicsBuffers` `26,5`) |
| ↳ imposto puro da ponte `E → R` (`Fill` + `CaptureHandles` + `TryPostDraw` self) | `111,0` (`45,9` + `45,8` + `19,3`) | `83,1` (`44,8` + `20,5` + `17,8`) |
| `GPUBack` parada por `GPURender` (`Channel<64>::Park` giro + sono ETL) | `82,6` (`62,2` + `20,4`; 73% `CatchUpRender`, 23% `LendDraw`) | `109,3` (`76,3` + `33,0`; 77% `CatchUpRender`, `40,2` só em `Draw → LendDraw`) |
| `GPUBack` → `KeplerCompute::CallMethod` (`DispatchCompute`) | `105,9` (`61,5`) | `72,2` (`48,4`) |
| `GPUBack` → `BackLoopImpl` self + `Execute` + `ProcessDirtyRegisters` (inclui ~80 ms/s de giro ocioso de `9.4`) | `154,1` | `185,5` |
| **Teto limpo de E5 (ETL):** `GPUBack` acordada por `CPUCore_0..5` (contenção de trava) | `36,6` (`910/s`) | `44,2` (`1.470/s`) |
| Contenção de processo (`RtlpAcquireSRWLockExclusiveContended`) / `OnCPUWrite` (núcleos CPU) | `62,2` / — | `88,2` / `205,0` (`GPU` espera `CPUCore_3`/`0` `120,4 ms/s`) |

- **A trás (`GPUBack`) é o muro nos dois jogos, com `GPURender` ~67% ociosa** (medido, perfil + ETL): `TryPostDraw` +
  paradas por `GPURender` consomem **`452 ms/s` no Ocarina e `416 ms/s` no FE** (>50% da thread gargalo). Isso casa
  com o teto corrigido de E2 em `10.28` (`30,3 → 21,6 ms`, `−8,7 ms` só em draws; `18,6 ms` draws+dispatches): **E2 é
  a maior alavanca comum aos dois jogos** (desenho em `10.29`).
- **Teto limpo de E5 (travas CPU↔GPU):** no ETL, o tempo em que `GPUBack` fica bloqueada esperando núcleos da CPU é
  `36,6 ms/s` no Ocarina e `44,2 ms/s` no FE (~1–1,5 ms/quadro direto na trás), mais `205 ms/s` de `OnCPUWrite` nos
  núcleos do FE e `120,4 ms/s` da frente esperando `CPUCore_3`/`0` — justifica um **E5 enxuto** (focado em contenção
  real de `buffer_cache.mutex` / `OnCPUWrite`), **depois de E2**.
- **Núcleo 0 do jogo:** 76 a 79% do tempo próprio em código do JIT, sem nome; não dá para separar trabalho de laço de
  espera do jogo por aqui.
- **Sinal lateral (`9.4` e `10.24`):** o contador `landings over held CPU writes` (hipótese D1) **não é zero**
  (`45–110`/relato no Ocarina, `50–70` no FE); fica no radar antes de qualquer mudança em E4/E5.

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
- **Distância:** para 16,7 ms a trás tem de sair de ~24 ms de trabalho para ≤ 15. Só E2 move esse tamanho:
  equilibrar com a render leva a ~18 ms cada (hipótese); o resto sai de E3 a E5 e, depois do programa, dos cortes
  pelo perfil e do PGO.

### 10.2 As fases

| Fase | O que muda na forma | Grandeza que move (medida) | Previsto (hipótese) | Classe e caminho | O que derruba |
| --- | --- | --- | --- | --- | --- |
| E0 | Capturas de 9.1 | — | dá o peso de cada fase, a base de medida e a linha de corte de E2 | testador | o save não abre nas referências embaixo da sacada: vale só a nossa |
| E1 | **Ciclo de vida com um dono e quatro fases:** parar produtores (núcleos do jogo, esperas canceladas), parar frente e trás, drenar e parar a render, drenar o worker; só então destruir caches e estado. Os quatro ganchos globais viram registro desse dono. **Poda:** sai todo modo de política que não é padrão, nem o exato do padrão relaxado, nem o `verify` dele, nem tem A/B aberto | três defeitos de vida em quatro dias (32.209 a 32.213) | nenhum travamento ao fechar nas rodadas seguintes (sem contagem própria: o usuário fechou o D2); quadro igual | contrato: desenho em rodada única, revisão do diff, partidas de abrir e fechar | um travamento ou crash ao fechar que a ordem das fases não explique |
| E5 | **Coerência de páginas fora da trava do cache de buffers (a fundação):** mapa plano por página (bits atômicos de modificado pela CPU e pela GPU, idade) no lugar de `interval_set` nos caminhos quentes; `OnCPUWrite` e `GetFlushArea` sem `buffer_cache.mutex`; proteção de leitura só nas páginas escritas pela GPU. O mapa é lido sem trava de qualquer thread: dá a idade por página que E4 usa e os bits de página que a frente consulta em E3 | 400 ms/s de trava no Ocarina, 854,6 ms/s no FE; `interval_set::subtract` 1,7% da trás | esperas de trava perto de 0; o jogo do FE descendo de 25,3 ms; o quadro do Ocarina muda pouco antes de E2 (a trás segue o muro) | contrato (coerência): desenho em rodada única, revisão, mutantes; atrás de política com o caminho de hoje intacto, A/B | divergência de imagem; as esperas de trava não caírem; a escrita do jogo em página em cache ficar mais cara |
| E3 | **Frente e trás sem fila no corte:** a frente só espera no corte quando há escrita da GPU em voo que alcance as páginas da entrada (registro de escritores publicado pela trás), não por todo bit de sync; draw de mesh indireto para as listas escritas pela GPU do Ocarina. Escritas de registrador em bloco no anel ficam fora por custo: teto de ~1 a 1,5 ms pelo perfil (`GpuSplit::Execute` 2,6% e `ProcessDirtyRegisters` 2,7%); a medida de `draw-path-plan.md` 32.164 e 32.165 (uma partida, `RelWithDebInfo`, atrás da espera de fences de então) não fecha o assunto, e elas voltam depois do programa | Ocarina ~295 ms/s de corte e dreno de lista; FE 442 ms/s sem lista escrita pela GPU | Ocarina: esperas no corte de 1.257/s para perto de 0 e a trás menos faminta (8,5% ociosa); quadro −1 a −2 ms, porque a trás segue o muro; FE na praça: a maior parte da cadeia de hoje | desempenho: experimento; o corte toca coerência de lista: `verify` contra o corte de hoje antes de promover | `verify` com diferença, as esperas no corte não caírem, ou o FE não descer |
| E4 | **Leitura de volta em lote e com idade:** as cópias adiantadas de vários dispatches entram num só envio, na fronteira de sincronização seguinte; a página que a CPU não lê por N quadros sai do conjunto, pela idade no mapa de E5 | 2.501 submits/s e 123 MiB/s no Ocarina; 1.601 cópias/s para 25 leituras no FE | submits/s ÷ 5; o quadro do Ocarina muda pouco antes de E2; FE mais | desempenho: experimento | `Read back wait` subir (hoje 97 leituras/s esperam, 195 ms/s), `missed` sair de ~0, o brilho mudar, ou o quadro não descer. O `landed before` cai sozinho quando páginas frias saem e não é critério (H3) |
| E2 | **Trás e render equilibradas (o eixo do programa):** o pacote E→R vira um registro imutável por draw, numa arena por quadro, com o anel medido em bytes. **Fica na trás, numa tomada só de `buffer_cache.mutex`:** coerência, endereços, handles e a cópia dos bytes do jogo para o stream (a ordem contra as escritas do jogo é dela). **Vai à render, sem ela tocar no cache de buffers:** escrita de descritores (`UpdateDescriptorQueue::AddBuffer`), `MakeDrawParams`, gravação dos binds de geometria e de uniformes. **Sai:** o espelho do `Maxwell3D` na render (`RenderViewState::Fill`, `WalkStages`), trocado pelo delta no pacote. Os catch-ups fora do draw (query, cópia, invalidação) viram pacotes postados. **Contrato a fechar no desenho:** o recurso citado num pacote vive até a render passar dele (destruição adiada pela posição da render) | Ocarina: trás 91,5% contra render 61% ociosa; FE na praça: trás 26,2 ms contra render 11,0 e 14,5 de giro; `TryPostDraw` 37,7% da trás, `ConfigureSplitImpl` 21,3%, `Fill` 3,4% (captura `b926b3c`); três tomadas da trava por draw (verificado, `vk_rasterizer.cpp` 1966, 2020 e 2030); 3.448 catch-ups/s | trás de ~24 para ~18 ms e render de ~11 para ~18 ms; quadro ~20 a 22 ms. Sem mover trabalho real de `TryPostDraw`, os 16,7 ms não fecham: E3 a E5 sozinhos não tiram ~9 ms da trás. A camada 2 (1,3 a 2,5 ms, `draw-path-plan.md` 32.145) não é teto: foi medida atrás de 268 ms/s de espera de fence e deixou a metade de buffers na trás | desempenho: experimento atrás de política, desligado, caminho antigo intacto (`AGENTS.md` 4.1); desenho curto do planejador depois de E4, no terreno limpo; a linha de corte sai de E0; revisão e A/B na promoção | a render subir sem a trás descer o mesmo tanto, os catch-ups crescerem, ou o quadro não descer 3 ms |

### 10.3 Regras do programa
- **Ordem por causa e consequência** (parecer do Neon, 2026-11-26, aceito): E0 e E1 juntos agora; depois E5, E3, E4
  e por último E2. Medir ou desenhar o meio do pipe com as pontas entupidas repete o SL-2, que escondeu o BAL
  (`draw-path-plan.md` 32.156 a 32.166): com a trás mais rápida, os cortes (E3) a deixam faminta e a descarga por
  dispatch das cópias adiantadas (E4; cada uma força um `scheduler.Flush()` com a render alcançada, verificado em
  `vk_rasterizer.cpp` 3281 a 3286 e 4575 a 4586) pesa mais; e E5 dá a E4 a idade por página e a E3 os bits sem trava,
  sem tabela provisória que depois se joga fora. **Troca:** se o desenho de E5 não fechar numa rodada de revisão,
  E3 passa à frente enquanto ele se resolve; E4 espera E5 de qualquer forma, e E2 fica por último.
- **Régua das fases de fundação (E5, E3, E4):** até E2 a trás é o muro do Ocarina, então o quadro dele pouco muda.
  Cada uma se julga pela grandeza direta que diz mover, pelo quadro do FE na praça e pelo Ocarina não piorar; o quadro
  do Ocarina decide em E2. É a regra de fundação de `AGENTS.md` 4.2: ninguém se apaga pelo quadro do Ocarina.
- **Proteção contra obra sem resultado** (usuário, 2026-11-26; `roles/planner.md` 2): (1) **teto limpo antes da obra:**
  cada fase mede o teto sem desligar trabalho útil do quadro (sonda que desliga upload/draw infla o teto e engana);
  quando o muro da trás esconde o teto, mede-se também com ele tirado (`diag_skip=draws`: o que sobra do quadro quando a
  trás não desenha); teto abaixo de 1 ms em todos os jogos de referência, a fase não começa, salvo se a seguinte depender
  dela. (2) **Medida do teto por fase:** E3, `gpu_written_lists=off` no FE da praça (lá não há página de lista; chave
  existente); E4, `diag_ceiling=early-no-flush` (pedido ao codador, `inbox/coder.md`, sem desligar cópias nem uploads);
  **E5, direto pelo ETL (`CSwitch`/`ReadyThread`) de E0** no Ocarina e no FE (em vez de `cpu-write-unmarked`, descartada
  por desligar uploads e inflar o teto); E2, `diag_skip=draws` no Ocarina. (3) **Ponto de parada antes de E2:** com E5,
  E3 e E4 no `dev`, o FE na praça (que tem teto próprio de **30 FPS / 33,33 ms**) precisa cravar `~33,3 ms`
  (`>40 ms/min ≈ 0`) **e** mostrar queda real no tempo de CPU de `front`/`back`/`game` compatível com os tetos (não se
  exige frametime abaixo do cap de 33,3 ms); se não apareceu, para e se replaneja antes de E2.
- **Anti-pingue-pongue na fundação (`roles/planner.md` 2):** no máximo 1 desenho + 1 delta em E1 e E5; passou disso,
  fatia-se no menor contrato que entrega o necessário ou outra fase passa à frente. Antes de qualquer pedido ao codador,
  conferir no código os fallbacks do caminho alvo e a definição exata de cada contador usado em "o que derruba".
- **Cada fase sai com:** a grandeza que diz mover, medida antes e depois na mesma sessão; "previsto X, medido Y" na
  linha da fase; as políticas que ela torna velhas fora no commit seguinte à promoção; o código novo no arquivo do
  seu assunto, não nos três grandes (`vk_rasterizer.cpp` 5.980 linhas, `buffer_cache.h` 4.662,
  `vk_graphics_pipeline.cpp` 3.607). A divisão dos três acontece assim, fase a fase, não como refatoração à parte.
- **O que difere do Neon e do revisor** (parecer do revisor sobre `37fd9b32`, 2026-11-26, na conversa): (1) as cópias
  adiantadas servem o Ocarina (`nrte` −2,9 ms contra `nrta`), então E4 agrupa envios e esquece páginas frias em vez de
  cortar cópias; o tamanho do que servem não se lê no `landed before`, que é teto (H3); (2) a proteção seletiva fica
  dentro de E5, que mexe no mesmo contrato de páginas, mas não é de graça: as leituras lentas e as áreas derrubadas
  levam os núcleos às travas (H2, H6), e E5 vem logo depois de E1; (3) o FE da praça não é só a trás: a cadeia passa pelo
  corte (H4) e pela trava (H2), por isso E3 e E5 estão no programa mesmo com o Ocarina como marco; (4) os registradores
  em bloco ficam fora por custo, não por medida fechada (E3).
- **Parado até o fim do programa:** cortes de 1 a 2 ms escolhidos por perfil de uma thread; PGO (SL-0) por último.

### 10.4 Relato: sonda diag_ceiling=early-no-flush (codador, 2026-11-26; sobre `4a071d1`)

```text
Item: sonda `diag_ceiling` (teto do `Flush()` das cópias adiantadas, 10.3). Commits: `4a071d1..HEAD` (3 commits). Relato: `critical-path-study.md` 10.4.
Harnesses: policy-harness: 138 casos / 2823 asserções [policy-pure] (g++ e asan), 4 casos / 58 asserções os de `diag_ceiling`; 7 execuções reais (e2e/capture) passaram. back-stats-harness: 48 casos / 1289 asserções (bsh-asan).
Mutações: 13 de 13 derrubadas por asserção dos casos novos (`dce-*` em `mutants.py`); controles do executor passaram.
msvc-check: 8 arquivos, 8 verificados, 0 achados.
Não compilou na nuvem: `vk_rasterizer.cpp`, `back_thread_stats.cpp` (só `msvc-check`; o build completo é do Windows).
Só o Windows confirma: o teto medido (Ocarina) e que a linha `[DiagCeiling]` e o contador aparecem num log real.
Custo esperado: com `off`, um teste de modo (constante lida uma vez) nos dois sítios, sem contador; nenhum caminho por draw tocado.
Lacunas locais decididas: política no fim do registro (índice 45, a linha efetiva dos testes ganhou o sufixo `diag_ceiling=off`); decisão pura em `diag_ceiling.h` (`Flushes`, `CountsSkippedFlush`) usada pelos dois sítios; nova linha em `enabled-sites.tsv` para o `Enabled()` do contador.
Parei por: fim da entrega.
```

- Interação com `flush_list_copies` (dispatch): o `Flush` das cópias listadas (`RecordListedPageCopies`) nunca é suprimido; só a parte que `RecordEarlyDownloads` acrescentava. O contador só conta quando as cópias adiantadas pediram e as listadas não (verificado, `diag_ceiling.h` `CountsSkippedFlush`; `diag_ceiling.cpp`).
- Dúvida: sem `scheduler.Flush()` no `TickFrame`, o envio das cópias fica para o próximo natural (fim do quadro seguinte no pior caso); a espera de leitura que isso cria é justamente o que a sonda mede (hipótese).

### 10.6 Parecer do desenho E1 sobre `8084f228` (revisor, 2026-11-25)

**Veredito: bloqueado.** [B] abertos: E1-B1 a E1-B5.

- **[B] E1-B1 — Fechar a entrada sem cortar o progresso das esperas.** Na Fase 1, `is_powered_on=false` impede
  `DmaPusher::DispatchCalls` de avançar listas já aceitas (`src/video_core/dma_pusher.cpp:104–109`). Se uma lista
  ainda contém o incremento que libera um serviço, `NvHostCtrl` pode ficar preso em `WaitHost` depois de
  `StallApplication`. O predicado só aceita que o syncpoint avance, e `CloseServices` espera o servidor sair
  (`src/core/hle/service/nvdrv/devices/nvhost_ctrl.cpp:148–154`, `src/video_core/host1x/syncpoint_manager.cpp:72–100`,
  `src/core/hle/service/server_manager.cpp:97–104`). `SyncRequests::Stop` acorda a própria fila, que também serve
  `WaitForComposite` (`src/video_core/gpu.cpp:325–339,629–639`). A `sync_cv` da GPU tem um aviso e nenhum leitor
  (`gpu.cpp:418,680`). Um readback já submetido ainda espera o tick do dispositivo (`gpu.cpp:491–506`,
  `src/video_core/renderer_vulkan/vk_buffer_cache.cpp:946–968`). A junta real dos núcleos hoje está em
  `CpuManager::Shutdown` (`src/core/cpu_manager.cpp:37–43`), que o desenho põe na Fase 4.
  **Fecha quando** a Fase 1 fechar a admissão e especificar, para cada espera, quem ainda garante progresso ou como
  ocorre o cancelamento e a devolução da memória. Incluir a entrada cheia de `PushCommand`
  (`src/video_core/gpu_thread.cpp:232–249`) e a barreira efetiva dos produtores antes da Fase 2. O teste deve
  fechar com um syncpoint pendente de lista, um readback já submetido e um produtor parado na entrada, em casos
  controlados que falhem se a fonte de progresso for cortada cedo.

- **[B] E1-B2 — Manter os ganchos e o registro ativos até o último chamador.** A Fase 2 desarma
  `RenderPages::session` antes de `GPURender` aposentar seus pacotes. O registro de imagem em R chama
  `ImageRegistered`, que passa a retornar antes de marcar a imagem ou contar `read_ahead` quando a sessão está
  nula (`src/video_core/texture_cache/texture_cache.h:3073`, `src/video_core/render_pages.h:311–322`,
  `src/video_core/render_thread.h:287–299`). Além disso, a cerca de `SyncRequests` pode aposentar o registro
  de um `Composite` antes de o callback rodar, e o worker de tradução ainda pode publicar recusas após
  `FrameStats.End` (`src/video_core/gpu.cpp:573–595`, `src/video_core/renderer_vulkan/renderer_vulkan.cpp:276–283`,
  `src/video_core/renderer_vulkan/vk_pipeline_cache.cpp:1599–1602,1642–1648`,
  `src/video_core/frame_stats_session.cpp:162–175`). **Fecha quando** o desenho capturar título e ID com o loader
  vivo, acertar o término ou cancelamento dos callbacks de syncpoint que capturam `this`, manter cada gancho
  até seu último leitor e fechar o CSV após seus últimos produtores. O teste precisa reter um pacote de R, uma
  ação de composição e uma recusa de pipeline até a transição de fase, com asserções sobre seus efeitos.

- **[B] E1-B3 — A apresentação Vulkan e os descartes precisam de destino explícito.** `Present` deixa no
  scheduler um callback que ainda pode enfileirar um frame. Ao fechar depois de um `Composite` com apresentação
  assíncrona, esse último frame pode chegar à fila durante `WaitWorker`. `VulkanPresent` consome a fila e
  submete à GPU em outra thread. `WaitWorker` e `Finish` do scheduler não esperam essa apresentação. A ordem
  proposta admite submissão concorrente com o `WaitIdle` que já está no destrutor do renderer
  (`src/video_core/renderer_vulkan/vk_present_manager.cpp:190–203,318–358,585–602`,
  `src/video_core/renderer_vulkan/vk_scheduler.cpp:81–109`,
  `src/video_core/renderer_vulkan/renderer_vulkan.cpp:210–213`). Já `StopFenceThread` sai antes de consumir
  o restante da fila, inclusive callbacks de syncpoint, e `split.Stop(true)` apaga o anel depois da junta
  (`src/video_core/fence_manager.h:194–198,343–371`, `src/video_core/gpu_split.cpp:186–226`).
  **Fecha quando** o dono publicar a ordem terminal de quem ainda enfileira, de quem apresenta e de quem espera o
  dispositivo, e definir quais itens da frente, trás e cercas terminam ou são cancelados, com contagem e liberação
  dos recursos associados. Drenar o enfileiramento do scheduler antes de usar `WaitPresent`, ou cancelar com
  garantia equivalente. Reter em teste o enqueue da última apresentação e uma cerca ainda na fila. A falha de
  ordem ou uma segunda chamada de shutdown deve ser detectável pelas asserções de fila, recursos e estado.

- **[B] E1-B4 — A poda muda o braço `antigo`.** `docs/plan.md:63` mantém o conjunto anterior selecionável.
  Dos 11 valores de `antigo`, o rascunho fixa quatro nos da base nova: `front_wake=sleep→event`,
  `front_release_notes=inline→all`, `qmd_read=flush→inline` e `inline_upload_runs=word→run`
  (`tools/windows/vibeden.profiles.psd1:65–69`). O perfil resultante mistura configurações e perde o braço de
  comparação prometido. **Fecha quando** o teste comparar os 11 valores efetivos com o perfil anterior ou
  houver decisão explícita de aposentar esse braço com uma referência reproduzível e critérios de aceite atualizados.

- **[B] E1-B5 — E5 ainda precisa do caminho com trava para comparar coerência.** `held_write_answer=mirror`
  pode decidir pela leitura do espelho antes da consulta com trava (`src/core/memory.cpp:963–984`,
  `src/core/policy_registry.h:209–221`). A decisão registrada preserva `lock` para voltar em caso de defeito
  de imagem ou irregularidade e para o A/B do FE (`docs/history/draw-path-plan-record.md:904–914,1500–1502`).
  A poda fixa `mirror` já no E1, antes da fase que substitui o mapa e cuja medida é justamente a espera de
  `OnCPUWrite` (H2 e 10.2). **Fecha quando** a poda mantiver `lock` selecionável até E5 demonstrar um caminho
  exato equivalente e fechar a comparação, ou trouxer o fechamento anterior dessa obrigação com evidência.

- **[D] E1-D1 — Fechar a conta do caminho crítico por fase.** Uma ordem que mantém workers e dados vivos até a
  quiescência resolve a causa dos fechamentos, desde que cubra as dependências acima. Para E1, registrar a fase em
  que cada encerramento concluiu e o tempo de espera de produtor, R e worker. Usar quadro e cauda como orçamento
  de regressão. E0 continua precisando atribuir as esperas do Ocarina e do FE às threads que as causam (H2–H6).
  Rodar as cargas de jogo com os fallbacks de captura preservados e conferir valores efetivos, inclusive Vulkan
  com captura e caminho de apresentação síncrona (`src/core/policy_registry.h:929–957`,
  `src/video_core/renderer_vulkan/vk_present_manager.cpp:134`). As pendências explícitas da lista de Windows,
  `gpu_list_reads=entry/verify` e `acquire_answer=verify`, estão cobertas na enumeração da poda.

**Rodou:** sonda C++ com `SyncRequests` e `SyncpointManager` reais, quatro asserções sobre a cerca aposentada,
o callback posterior e a espera de host. Conferência das 45 chaves da tabela e dos 11 valores de cada perfil.
**Validação pendente:** implementação, integração Vulkan e rodadas Windows, pois a entrega é um desenho.

### 10.7 Desenho fechado de E1: ciclo de vida em quatro fases e poda de políticas (2026-11-26; fecha 10.6 sobre `39e7d12`)

Classe: **contrato** (`AGENTS.md` 2 e 4.2). Substitui o rascunho `10.5` (arquivado em `history/critical-path-study-record.md`) e **fecha** os 5 `[B]` e a `[D]` do parecer `10.6`. Entregue em duas frentes independentes e compiláveis: **Parte A (ciclo de vida + registro de ganchos)** e **Parte B (poda 45 → 24 políticas)**.

#### 10.7.1 Fechamento do parecer `10.6` (`E1-B1` a `E1-B5`, `E1-D1`)
- **`E1-B1` (incorporado):** `is_powered_on` permanece `true` durante a drenagem dos produtores na Fase 1 (não congela `DmaPusher::DispatchCalls` em `dma_pusher.cpp:106` nem trava `NvHostCtrl`/`WaitHost`); `SyncpointManager::CancelWaits()` acorda `WaitHost`/`WaitGuest` no shutdown (`syncpoint_manager.cpp:72–101`); `CpuManager::Shutdown()` sobe para a Fase 1 logo após `kernel.ShutdownCores()` (junta de fato todos os `CPUCore_N` OS threads antes da Fase 2); removida referência indevida a `sync_cv` (`WaitForComposite` usa `SyncRequests`); `PushCommand` segue consumido pela thread `GPU` viva durante a Fase 1; `is_powered_on = false` só baixa no fim da Fase 1, com zero produtores vivos.
- **`E1-B2` (incorporado):** desarme dos ganchos dividido por leitor real: `Hooks().ClearFrontBack()` na Fase 2 (após `GPU`/`GPUBack` juntarem: `draw_thread_hook`, `stream_write_hook`, `front_drain_hook`, `flush_carried_hook`) e `Hooks().ClearRender()` na Fase 3 (logo após `render_thread->Stop()` juntar `GPURender`: `RenderPages::session`); `SyncpointManager::ClearPendingActions()` na Fase 2 destrói callbacks pendentes de `Composite` (capturando `GPU::Impl*`, `gpu.cpp:579–593`) antes da Fase 3/4; `frame_stats.End(program_id, title, title_known)` vai para o fim da Fase 3 (após drenar workers de pipeline), usando `(program_id, title)` capturados na Fase 1 com `app_loader` vivo.
- **`E1-B3` (incorporado):** ordem terminal explícita na Fase 4: `scheduler.WaitWorker()` → `present_manager.WaitPresent()` → `present_manager.Stop()` (junta `VulkanPresent` quando `use_present_thread=true`; no-op seguro em modo síncrono) → `scheduler.Finish()` → `device.GetLogical().WaitIdle()`, tudo com `channels`, `Maxwell3D`, `shader_notify` e caches ainda vivos. Restos em `FenceManager`, `GpuSplit` e `SyncpointManager` após o fim dos produtores são descartados de forma limpa com contagem em `[SessionLifecycle]` se > 0 (`AGENTS.md` 5.1).
- **`E1-B4` (decisão do usuário, 2026-11-26):** perfil **`antigo` aposentado**. A `base-nova` já está promovida no `main` (`76f1eb3b`), que é a âncora reproduzível por SHA (`AGENTS.md` 4).
- **`E1-B5` (incorporado):** **`held_write_answer` (`mirror`/`lock`) mantida intacta** até E5 substituir o mapa de páginas e fechar a comparação. A poda vai de **45 → 24 políticas** (21 removidas inteiras + 6 enxugadas + 18 intactas = 45).
- **`E1-D1` (incorporado):** log `[SessionLifecycle]` ao concluir o shutdown imprime a fase atingida, os tempos por fase (ms) e as contagens de descartes (`syncpoints`, `fences`, `ring`, `violations`).
- **Escopo dos testes (`roles/planner.md` 4 — rebaixamento fundamentado da parcela sintética de `E1-B1..B3`):** em vez de montar mocks sintéticos de kernel/Vulkan prendendo simultaneamente pacote de R, ação de composição, recusa de pipeline, `Present` em voo e fila cheia de `PushCommand` (custo alto e fora do que compila na nuvem), a nuvem valida com rigor a máquina de estados, a separação `ClearFrontBack`/`ClearRender`, `SyncpointManager::CancelWaits`/`ClearPendingActions`, idempotência, TSan e mutantes; a integração real com `VulkanPresent`, kernel e `capture_compat=on` / apresentação síncrona valida-se nas partidas Windows. Risco residual: regressão de ordenação específica do backend Vulkan apareceria na bateria Windows de abrir/fechar antes do `main`.

#### 10.7.2 Parte A — Dono único, 4 fases e registro dos ganchos (`src/video_core/session_lifecycle.h`)
- **Header puro (compila e testa na nuvem):** `VideoCommon::SessionLifecycle` + `VideoCommon::SessionHooks` em `src/video_core/session_lifecycle.h`.
- **Estados monotônicos:** `Idle` → `Running` → `StoppingProducers` (Fase 1) → `StoppingFrontBack` (Fase 2) → `StoppingRenderFences` (Fase 3) → `DrainingWorker` (Fase 4) → `Stopped` (`Reset()` volta `Stopped → Idle` só no início da sessão seguinte).
- **Idempotência e não-silêncio (`AGENTS.md` 5.1):** `Shutdown()` é idempotente (chamada repetida, de `Idle`, ou falha parcial de `Load` em `core.cpp:399, 433`), sempre na thread de controle. Registro fora de `Idle`/`Running`, desarme fora de ordem ou `Reset()` fora de `Idle`/`Stopped` loga `LOG_ERROR` `[SessionLifecycle]` e incrementa `violations`.
- **As quatro fases em `System::Impl::ShutdownMainProcess()` (`src/core/core.cpp:485–542`):**

| Fase | Estado | Ordem exata de execução | Pós-condição garantida |
| --- | --- | --- | --- |
| **1** | `StoppingProducers` | (1) `debug_service.reset()`, `SetShuttingDown(true)`, `exit_locked=false`, `exit_requested=false`, `stop_event.request_stop()`, `ADPF::Shutdown()`, captura `(program_id, title, title_known)` com `app_loader` vivo. (2) **`gpu_core->BeginShutdown()`**: marca `shutting_down=true`, `sync_ops.Stop()` + `ServeSyncRequests()` (destrava `WaitForSyncOperation`/`OnCPURead`/`WaitForComposite`), `CmdDiag::Cancel(true)`, acorda `FrontWake::SessionEvent()` — mantendo `is_powered_on=true` e `GPU`/`GPUBack`/`VulkanWorker` vivos para progresso de `DmaPusher`, `PushCommand` e `WaitForHostRead`. (3) **`host1x_core->GetSyncpointManager().CancelWaits()`** (acorda `WaitHost`/`WaitGuest` para `CloseServices` nunca travar em `NvHostCtrl`). (4) `core_timing.SyncPause(false)`, `Network::CancelPendingSocketOperations()`, `kernel.SuspendEmulation(true)`, `kernel.CloseServices()`, `kernel.ShutdownCores()`, **`cpu_manager.Shutdown()`** (join efetivo de todas as OS threads `CPUCore_N`), `services.reset()`, `service_manager.reset()`, `fs_controller.Reset()`, `cheat_engine.reset()`, `core_timing.ClearPendingEvents()`, `audio_core.reset()`. (5) Só agora **`is_powered_on = false`**. | **Zero produtores vivos** (`CPUCore_N` já juntados via `cpu_manager.Shutdown()`, serviços HLE, `debug_service`, áudio encerrados). Sem deadlock em `DmaPusher`, `PushCommand`, `WaitHost`, `WaitForComposite` ou `WaitForHostRead`. |
| **2** | `StoppingFrontBack` | (1) **`gpu_core->StopFrontAndBack()`**: acorda `FrontWake::SessionEvent()`, junta `ThreadManager::thread` (`GPU`); o fim do laço em `gpu_thread.cpp:185` passa **`split.Stop(/*session_end=*/true)`** (junta `GPUBack` sem `on_stop`/`TakeDrawThread` e conta entradas descartadas do anel se > 0). (2) `CmdDiag::AfterJoin()`, dreno residual de `sync_ops` + `ServeSyncRequests()`. (3) **`host1x_core->GetSyncpointManager().ClearPendingActions()`** (destrói callbacks pendentes de `Composite` que capturam `GPU::Impl*`, contando descartes se > 0). (4) **`SessionLifecycle::Current().Hooks().ClearFrontBack()`** (desarma `draw_thread_hook`, `stream_write_hook`, `front_drain_hook`, `flush_carried_hook`). | `GPU` e `GPUBack` juntados; zero chamadores dos 4 ganchos de frente/trás; zero callbacks pendentes com `GPU::Impl*`; zero produtores de pacotes para `GPURender`. |
| **3** | `StoppingRenderFences` | (1) **`gpu_core->StopRenderAndFences(program_id, title, title_known)`** → `RendererBase::StopThreads()` (em `RendererVulkan` → `RasterizerVulkan::StopThreads()`): (a) se `render_thread`: `render_thread->Stop()` (drena pacotes pendentes e junta `GPURender`), `scheduler.SetOwnerCheck(nullptr, nullptr)`, `fatal_halt=false`; (b) **`SessionLifecycle::Current().Hooks().ClearRender()`** (desarma `RenderPages::session` após `GPURender` parar); (c) **`fence_manager.Stop()`** (chama `StopFenceThread`, junta `GPUFencingThread` e descarta fila residual contando descartes se > 0); (d) drena workers de `pipeline_cache` (`workers`, `translation_workers`, `serialization_thread`); (e) retira `command_capture` se ativo. (2) **`frame_stats.End(program_id, title, title_known)`** (zero produtores de stats ou recusas de pipeline vivos). | `GPURender`, `GPUFencingThread` e workers de pipeline parados; `RenderPages::session` desarmado sem leitor vivo; CSV de `frame_stats` fechado completo. |
| **4** | `DrainingWorker` → `Stopped` | (1) **`gpu_core->DrainWorker()`** → `RendererBase::DrainWorker()` (em `RendererVulkan`: **`scheduler.WaitWorker()`** → **`present_manager.WaitPresent()`** → **`present_manager.Stop()`** [junta `VulkanPresent` se assíncrono] → **`scheduler.Finish()`** → `scheduler.RegisterOnSubmit([] {})` → `device.GetLogical().WaitIdle()`, tudo com `channels`, `Maxwell3D`, `shader_notify`, `state_tracker` e caches vivos). (2) Loga resumo `[SessionLifecycle]` (fase final, tempos por fase em ms, descartes e `violations`). (3) `app_loader.reset()`, `gpu_core.reset()` (`GPU::Impl` ordenado para `renderer` destruir antes de `channels` e `shader_notify`, removendo o hack `get_deleter()`/`release()` de `gpu.cpp:124–127`; `~RasterizerVulkan` verifica idempotentemente Fases 2–4 com `LOG_WARNING` em fallback), `host1x_core.reset()`, `perf_stats.reset()`, `debugger.reset()`, `general_channel_event`/`context.reset()`, `kernel.Shutdown()`, `ListDiag::EndSession()`, `ReportHealth()`, `stop_event={}`, `Network::RestartSocketOperations()`, `arp_manager.ResetAll()`. | `VulkanWorker` e `VulkanPresent` drenados e parados antes de qualquer destrutor de cache/canal (elimina `32.209` e corrida com `WaitIdle`); estado `Stopped`; 2ª partida no mesmo processo (`Stats-B1`) começa limpa. |

- **Ganchos no caminho quente:** `SessionHooks` dentro de `SessionLifecycle` substitui os 4 `inline` soltos (`draw_thread_hook`, `stream_write_hook`, `front_drain_hook`, `flush_carried_hook`) e `RenderPages::session`, mantendo o mesmo custo de leitura (uma carga atômica acquire, zero mutex/alocação). `ClearIfOwner(this)` idempotente no `~RasterizerVulkan` só para falha de construtor (com `LOG_WARNING`).

#### 10.7.3 Parte B — Poda das políticas decididas (45 → 24 políticas em `src/core/policy_registry.h`)
1. **21 políticas removidas inteiras (fixadas no padrão promovido ao `main`):**
   - **Exatas já no `main` / bissecção encerrada (16):** `held_write_merge` (`on`), `buffer_table_depth_on_color` (`null`), `alias_copy_upload` (`skip`), `front_instance_loop` (`on`), `buffer_table_depth_compare` (`bind`), `compute_write_order` (`barrier`), `draw_shortcuts` (`on`), `quiet_invalidations` (`on`), `ring_shortcuts` (`on`), `macro_on_back` (`on`), `front_publish` (`back-idle`), `geometry_bind_memo` (`on`), `front_wake` (`event`), `front_release_notes` (`all`), `qmd_read` (`inline`), `inline_upload_runs` (`run`).
   - **Substituídas / encerradas / rejeitadas (5):** `guest_memory_import` (sonda UM-0, `off`); `draw_sides` (fixo `split` onde `UsesSplitBody()`; apaga `draw_side_worker.h`, a thread morta `DrawSideWorker`, `tests/video_core/draw_side_worker.cpp` e o macro `DRAW_SIDE_BACK_ONLY`; mantém helper mínimo `Relax()`); `buffer_commands` (remove política e `verify`; `BufferCommands::Stager` fica interno sob `render_thread=on` até E2); `uniform_stream_reuse` (apaga política, `uniform_stream_reuse.h` e testes); `release_landing` (fixo `at-once`, remove `fenced`/SL-2).
2. **6 políticas enxugadas:** `native_table_pointers` (sai `direct` → `bind`/`off`); `vk_pipeline_cache` (sai `driver` → `auto`/`app`); `guest_counter_read` (sai `inline` → `plain`/`fenced`); `gpu_list_reads` (sai `cut` → `auto`/`entry`/`verify`); `render_thread` (saem `lent`/`verify` → `on`/`off`); `native_read_back` (saem `trap`/`trap-async` → `trap-early`/`fence`/`trap-early-check`).
3. **18 políticas mantidas intactas:** `held_write_answer` (`mirror`/`lock`, mantida até E5), `held_write_grain` (`grain-4`/`legacy-64`, alias `EDEN_DIRTY_GRAIN`), `contained_images` (`discard`/`keep`), `native_gpu_time` (`nanoseconds`/`legacy-ticks`), `barrier_noop_fallback` (`on`/`off`), `texture_handle_float_arm` (`accept`/`refuse`), `native_form_bits` (`warn`/`refuse`), `native_acquire_fences` (`idle`/`force`/`quiet`), `gpu_written_lists` (`indirect`/`cut`/`off`), `macro_memory_reads` (`snapshot`/`drain`/`verify`), `diag_skip` (`off`/`draw-calls`/`draws`/`draws-dispatches`), `superseded_targets` (`sweep`/`keep`), `acquire_answer` (`noted`/`drain`/`verify`), `gpu_thread_placement` (`pin`/`off`), `capture_compat` (`off`/`on`), `macro_query_reads` (`stale`/`exact`), `collector_reach` (`skip-free`/`legacy`), `acquire_equal` (`latched`/`drain`). *(Se `diag_ceiling` já estiver no `dev` antes da Parte B, preserva-a até o fim dos tetos.)*
4. **Perfis e docs no mesmo commit da Parte B:** `tools/windows/vibeden.profiles.psd1` aposenta `antigo` e os perfis mortos (`sl`, `sl-todas`, `combo-sl`, `nrt`, `nrta`, `iur`, `qmdi`, `sl134`), e enxuga `base-nova` para as 7 chaves sobreviventes (`gpu_thread_placement`, `render_thread`, `macro_query_reads`, `gpu_written_lists`, `acquire_equal`, `native_acquire_fences`, `native_read_back`). Atualiza `docs/env-switches.md`, `docs/code-index.md` e `docs/plan.md` 4.

#### 10.7.4 O que NÃO muda, verificação e critério de aceite
- **Não muda:** semântica de renderização, coerência de cache, escalonamento de macros, `SyncRequests` (reaproveitado na Fase 1/2), `StopFenceThread` (reaproveitado na Fase 3), `TimingThreadStop`, `src/yuzu/` (outra sessão).
- **Testes novos na nuvem (`src/tests/video_core/session_lifecycle.cpp` no `frame-stats-harness`, `-O2`, TSan e ASan+UBSan):** (1) ordem estrita das 4 fases e registro de tempos/descartes; (2) idempotência (`Shutdown` repetido, de `Idle`, de falha parcial de `Load`); (3) separação `ClearFrontBack` (Fase 2) vs `ClearRender` (Fase 3) + `ClearIfOwner` com aviso contado; (4) erro contado (`violations`) em registro/reset fora de estado; (5) `SyncpointManager::CancelWaits()` acordando `WaitHost`/`WaitGuest` e `ClearPendingActions()` descartando callbacks pendentes com contagem; (6) teste TSan concorrente de produtor encerrado antes de `ClearFrontBack`/`ClearRender`; (7) mutantes dedicados em `tools/frame-stats-harness/session-lifecycle-mutants.py` (100% derrubados).
- **Harnesses e checks (`AGENTS.md` 6):** `frame-stats-harness`, `policy-harness` (contagem para 24 políticas, ou 25 se `diag_ceiling` estiver junto, + mutantes), `back-stats-harness`, `command-list-harness`, `gpu-written-lists-harness`, `sh tools/msvc-check/run.sh <base>` com 0 achados.
- **Windows:** partidas de abrir e fechar (`quit` e menu) nos 4 jogos + 2ª partida no mesmo processo (`Stats-B1`) + teste rápido de `capture_compat=on` e apresentação síncrona sem travamento nem crash `0xC0000005` (`[SessionLifecycle]` e `[Health]` presentes, `violations=0`); quadro do Ocarina e do FE dentro do ruído (orçamento `AGENTS.md` 4).
- **O que derruba:** travamento/crash ao abrir ou fechar, regressão > 3% em qualquer jogo de referência, ou quebra de `capture_compat=on` / Switch 1.



### 10.8 Relato: E1 Parte B, poda de 45 para 25 políticas (codador, 2026-11-26; sobre 2521e1b2)

```text
Item: E1 Parte B (10.7.3 e 10.7.4). Commits: `2521e1b2..HEAD` (5 commits). Relato: `critical-path-study.md` 10.8.
Harnesses: policy-harness: 107 casos / 1690 asserções (g++ e asan); frame-stats-harness: 506 casos (três builds, 1343890 asserções); back-stats-harness: 48 casos / 1278 asserções; command-list-harness: 12/161/37 casos nos três builds; gpu-written-lists-harness: 22 e 98 casos; cq-harness, query-publication-harness (12 e 16 casos), clear-cover-harness e `[buffer-texture-view]` (2 casos / 532 asserções) verdes; perf-report 56 testes; `stats_sites.py --check`, `docs_check.py --check` e `code_index.py --check` com 0 problemas.
Mutações: policy-harness 60 de 60 derrubadas (as novas e as mudadas: `nrb-*`, `rth-*`, `table-pointers-*`, `pipeline-cache-*`, `gpu-lists-*`, `gcr-*`, `glr-*`, `cwo-*`, `observed-merge-alias-*`, `cc-keeps-*`); `geometry-binding-memo` 16, `draw-shortcuts` 34, `ring-shortcuts` 26, `draw-split` 39, `buffer-commands` 34, `qmd-read` 9, todas derrubadas; back-stats 7 derrubadas (as de `rth-*`, `bcm-*` e `mark-not-gated`); controles do executor 11 de 11.
msvc-check: 91 arquivos, 87 verificados, 0 parciais, 4 não verificados (`arm_dynarmic_64.cpp`, `blit_image.cpp`, `vk_compute_pass.cpp`, `vulkan_wrapper.cpp`: faltam cabeçalhos), 0 falhas, 0 achados.
Não compilou na nuvem: nenhum arquivo é compilado por completo (build Vulkan, `core.cpp`, `gpu.cpp`, `memory.cpp`, `buffer_cache.h` instanciado, `vk_*`: só `msvc-check`).
Só o Windows confirma: build MSVC completo; que nenhum padrão mudou (linha `[Policy]` do log com 25 políticas e as chaves aposentadas em `observed`); partidas dos 4 jogos de referência com o desenho dividido e o lado de buffers em pacote já fixos.
Custo esperado: nenhum caminho novo; saem testes de modo (lidos uma vez) e ramos mortos nos caminhos por draw (`draw_shortcuts`, `ring_shortcuts`, `geometry_bind_memo`, `quiet_invalidations`, lado de buffers, `DrawSideWorker` e `DRAW_SIDE_BACK_ONLY`); a medida em jogo falta.
Lacunas locais decididas: `IndexOf(nome)` e `Sel(resolução, "nome")` no registro no lugar do índice posicional (commit à parte, antes da poda); `EDEN_HELD_WRITE_MERGE` virou chave observada sem efeito (nota `retired alias`); sob `render_thread=on` o runtime usa o `Stager` e sob `off` o direto; `Relax()` mínimo em `render_thread.h`; `tools/frame-stats-harness/*-mutants.py` e `mutants.py` do back-stats e da policy: padrões velhos reescritos (ver abaixo).
Parei por: fim da entrega.
```

- Nenhum padrão do registro difere do desenho: os 21 valores fixos são os padrões de `2521e1b2`.
- Aparados: `native_table_pointers` (sem `direct`), `vk_pipeline_cache` (sem `driver`; o modo efetivo `Driver` do `Auto` fica), `guest_counter_read` (sem `inline`; saíram `guest_counter_inline.h` e o bloco do `arm_dynarmic_64.cpp`), `gpu_list_reads` (sem `cut`), `render_thread` (sem `lent` e `verify`), `native_read_back` (sem `trap` e `trap-async`). `held_write_answer` intacta.
- Perfis aposentados: `antigo`, `sl`, `sl-todas`, `combo-sl`, `nrt`, `nrta`, `iur`, `qmdi`, `sl134`; `base-nova` ficou com as sete chaves que sobraram.
- [D] deixado de propósito (cabeçalhos puros com teste e mutante próprios, caros de tirar sem ganho): `macro_on_back.h` `Mode::Off`/`Verify` e a simulação do `maxwell_3d.cpp`; `ring_publish.h` `Mode::Batch`; `inline_upload_runs.h` `Mode::Word`; `FrontReleaseNotes::Format(all=false)`; `buffer_commands.h` `Mode::Verify` e `NoteReplay`; `render_view.h` E3 (`FormatChecks`) e os enums `ModeLent`/`Verify`; o nível `Shader::NativeTablePointers::Direct` do `shader_recompiler`; o balde `BackStats::SideJoin`; `inline_cntpct_*` do dynarmic em `externals`; comentários antigos que ainda citam `render_thread=verify`, `native_read_back=trap` e `draw_sides=parallel`; o ramo de mapa nulo de `quiet_pages` (OpenGL e backend nulo).
- Mutantes velhos, já desatualizados em `2521e1b2`, reescritos: `buffer-commands` (`end-without-replay`, `full-not-replayed`, `line-take-resets-total`, `replay-gate-not-cleared` casava 2 vezes), `back-stats` `rth-line-full` (faltava `seal_alarm`); `policy-harness` aceita o nome `compute write order` na lista pura. Sem teste que os cubra, `rth-view-not-taken` saiu com o `verify`. Perdeu-se o teste de `TrackerSets` dentro de um lado com a `LateSets`; o `draw-split` ganhou um caso novo e o mutante `tracker-sets-not-noted-by-side` passou a morrer (antes sobrevivia: 0 de 16).
- Já abertos antes da poda e não mexidos (hipótese: nasceram de cabeçalhos que mudaram depois dos scripts): `clear-cover` `gcb-walked-cap-1024` sobrevive (`collector_budget.h`, 0 de 14); `cq-harness` `fsn-md-host-wait-ignored` (padrão 0 vezes); `command-list-harness` `kepler-early-run` (padrão casa 3 vezes em `kepler_compute.cpp`); `back-stats-harness` `rpu-idle-as-batch` (padrão velho). O script de cada um para no primeiro, então os mutantes depois deles não rodaram: `clear-cover` e `cq-harness` depois do primeiro defeito; `command-list` e o resto do `back-stats` inteiros.
- Os commits agrupam o código numa mudança grande: os consumidores se entrelaçam (o mesmo arquivo de teste e de política mexe em vários), então só o primeiro e o segundo são compiláveis sozinhos de forma independente.

### 10.9 Relato: E1 Parte A, ciclo de vida em quatro fases (codador, 2026-11-26; sobre `9620b803`)

```text
Item: E1 Parte A (10.7.2 e 10.7.4). Commits: `9620b803..bbca79d0` (5 commits). Relato: `critical-path-study.md` 10.9.
Harnesses: frame-stats-harness: 515 casos / 1344097 asserções nos três builds (9 casos novos `[session-lifecycle]`); policy-harness: 105 casos / 1690 asserções (seis builds) e as 11 seleções de 1 caso; back-stats-harness: 48 casos / 1278 asserções (seis rodadas); command-list-harness: 31, 16, 3 e 1 casos nos três builds (fmt 12 da pasta do `msvc-check`); gpu-written-lists-harness: 22 e 98 casos; `stats_sites.py --check`, `docs_check.py --check` e `--commits`, `code_index.py --check`: 0 problemas.
Mutações: `session-lifecycle-mutants.py` 48 de 48 derrubadas por asserção (40 no cabeçalho, 8 no `syncpoint_manager.cpp`); controle 0 de 9; controles do executor 11 de 11; `render-thread-mutants.py take-draw-thread-noop` (padrão reescrito) derrubado.
msvc-check: 27 arquivos, 26 verificados, 0 parciais, 1 não verificado (`vk_present_manager.cpp`: falta `vulkan/vk_enum_string_helper.h`), 0 falhas, 0 achados.
Não compilou na nuvem: `core/core.cpp`, `video_core/gpu.cpp`, `vk_rasterizer.cpp`, `renderer_vulkan.cpp`, `vk_pipeline_cache.cpp`, `vk_present_manager.cpp`, `nvhost_ctrl.cpp` (só `msvc-check`; o último sem verificação).
Só o Windows confirma: abrir e fechar (`quit` e menu) nos 4 jogos, 2ª partida no mesmo processo (`Stats-B1`), `capture_compat=on` e apresentação síncrona, sem travar nem `0xC0000005`; a linha `[SessionLifecycle] state=Stopped ... violations=0` e nenhum `[SessionLifecycle]` de aviso no log; quadro do Ocarina e do FE no ruído.
Custo esperado: no caminho quente, os cinco leitores dos ganchos fazem a mesma carga acquire de um global de inicialização constante (`constinit`); nada novo por draw. O fechamento passa a esperar a fila do worker e da apresentação antes de destruir caches.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Desvio (acréscimo fora de 10.7):** `~nvhost_ctrl` desregistra as ações de host das esperas ainda armadas (`src/core/hle/service/nvdrv/devices/nvhost_ctrl.cpp:32`), como `IocCtrlClearEventWait` já faz. Motivo: a Fase 1 destrói os serviços (`services.reset()`) com `GPU`/`GPUBack`/`GPUFencingThread` vivos, e a ação registrada em `nvhost_ctrl.cpp:214–221` captura `this`; um `IncrementHost` de cerca depois disso rodaria um `nvhost_ctrl` liberado (verificado por leitura; antes só a thread de cercas tinha essa janela). Commit próprio (`32c0a8dc`), para o revisor aceitar ou pedir outro dono.
- **Desvio de nome:** o desarme é `SessionLifecycle::Current().ClearFrontBack()` / `ClearRender()` / `ClearIfOwner()` (no dono, que confere o estado), não `Hooks().ClearFrontBack()`; `Hooks()` só lê. O registro é por `ArmDrawThread`, `ArmStreamWrite`, `ArmFrontDrain`, `ArmFlushCarried`, `ArmRenderPages`.
- **Lacuna decidida:** o cabeçalho é puro, então o `LOG_ERROR`/`LOG_WARNING` `[SessionLifecycle]` sai por um sink (`SetSink`) que `core.cpp` instala no `Load`; sem sink, só conta. `Reset()` no início do `Load`, `Begin()` no fim do `Load` com sucesso; um `Load` que falha deixa `Idle`, e o `Shutdown` de lá roda as quatro fases uma vez; o segundo `ShutdownMainProcess` (o do frontend depois da falha) não faz nada e diz isso em `LOG_INFO`.
- **Lacuna decidida:** "drena workers de `pipeline_cache`" ficou como parar e juntar (`Common::StatefulThreadWorker::StopAndJoin`): cada worker termina a tarefa em curso e as da fila caem sem rodar, contadas em `pipeline_tasks`, como o destrutor já fazia; drenar a fila inteira podia segurar o fechamento numa rajada de compilação.
- **Lacuna decidida:** `FenceManager::Stop()` junta a thread e descarta a fila restante sem rodar as operações, contada em `fences`; `GpuSplit::Stop(true)` conta em `ring` as palavras escritas e não executadas (`write_position - consumed`); `ClearPendingActions` conta em `syncpoints`. Também é violação um gancho ainda armado depois da Fase 2 ou 3 (desarmado na hora), além do que 10.7.2 lista.
- **Lacuna decidida:** `command_capture` sai na Fase 3 (`RasterizerVulkan::StopThreads`), antes do `WaitWorker` da Fase 4, como 10.7.2 pede; o staging usa `FreeDeferredStagingBuffer`. `~RasterizerVulkan` e `~RendererVulkan` sem as fases avisam (`LOG_WARNING [SessionLifecycle]`) e fazem a ordem antiga, agora com `WaitPresent` e `PresentManager::Stop` antes do `WaitIdle`.
- **Risco para o Windows (hipótese):** com `is_powered_on=true` durante `CloseServices`, `ServiceFrameworkBase::HandleSyncRequest` (`src/core/hle/service/service.cpp:176`) volta a escrever a resposta na memória do convidado, que ainda vive até `kernel.Shutdown()`; e a `GPU` consome listas com os serviços sendo destruídos. A ordem é a de 10.7.2; a bateria de abrir e fechar decide.
### 10.10 Parecer do diff da sonda de E4 sobre `86a844fb` (revisor, 2026-11-26)

**Veredito: aprovado.** [B] abertos: nenhum.

- **[D] DCE-D1 — A remoção de um pedido de envio pode reaparecer na leitura.** Os dois sítios só suprimem o
  pedido de `RecordEarlyDownloads`. O de `RecordListedPageCopies` mantém o envio pelo mesmo caminho, e o
  contador fica inativo com `off` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:945–950,3230–3256,4523–4537`).
  Uma leitura de cópia ainda no tick aberto força `SubmitForHostRead` antes de esperar
  (`src/video_core/buffer_cache/buffer_cache.h:373–407`). Portanto, `early-copy flushes skipped` conta decisões
  locais, e `submits/s` mede o efeito líquido. No A/B previsto para E0, ler ambos com `early ticks submitted by a
  read`, espera total de leitura, cópias adiantadas, cauda do quadro e imagem. Se cair só o contador dos sítios
  e os envios migrarem para a leitura, E4 precisa de uma fronteira de envio anterior a essa espera. Se caírem
  os envios totais, mas o quadro e a cauda não moverem, a hipótese de que esses envios limitam o trecho perde
  força. O teste da imagem continua necessário antes de aproveitar o resultado.

**Rodou:** leitura dos dois sítios, do consumidor do tick e dos contadores. **Validação pendente:** A/B em jogo para
medir o teto e confirmar o modo efetivo no log.

### 10.11 Parecer do diff de E1 Parte B sobre `86a844fb` (revisor, 2026-11-26)

**Veredito: aprovado.** [B] abertos: nenhum.

- **[D] E1-PODA-D1 — Lacuna no caminho real de Kepler.** O conserto de `kepler-early-run` em `7feef1e4` voltou
  a testar o laço correspondente no harness. As outras entradas de `KeplerCompute::FrontCallMultiMethod`
  ainda carecem de casos que derrubem mutações dos laços de `0x107` e `0xae` a `0xb0` (handoff do planejador,
  `d9bb2edc`). A alteração deixou a leitura inline como padrão fixo e preservou a leitura coerente nos demais
  QMDs (`src/video_core/engines/kepler_compute.cpp`, `ProcessNativeMethod`). Incorporar esses casos quando E3
  tocar o caminho de listas/Kepler. Diferença de comandos ou regressão demonstrada nesse caminho reabre o achado.

**Rodou:** sonda C++ dos registros de `2521e1b2` e `86a844fb`, quatro verificações. Contou 46 entradas com a
sonda de teto na base anterior e 25 na ponta, confirmou 21 retiradas e comparou os 25 padrões sobreviventes.
Também conferi `capture_compat` na projeção e nos consumidores Vulkan, `gpu_list_reads=entry/verify`,
`acquire_answer=verify`, `held_write_answer=lock/mirror` e o resultado interno `Driver` de `vk_pipeline_cache=auto`.
**Validação pendente:** build completo e linha de políticas nas partidas normais.

### 10.12 Parecer do diff de E1 Parte A sobre `86a844fb` (revisor, 2026-11-26)

**Veredito: bloqueado.** [B] abertos: E1-A-B1 a E1-A-B4. A junta de R e dos workers precede o fechamento do CSV,
e a ordem `WaitWorker → WaitPresent → Stop → Finish → WaitIdle` fecha o caminho de apresentação de 10.6.

- **[B] E1-A-B1 — O callback de `nvhost_ctrl` pode usar o evento depois da liberação.** Um pedido normal de
  espera assíncrona arma uma ação que captura `this`. O callback já em `Signalling` pode estar prestes a chamar
  `KEvent::Signal`, ou ter sinalizado e ainda precisar gravar `Signalled` em `events[slot]`. O destrutor só
  entra no guard do `SyncpointManager` para `Waiting`; em `Signalling` libera os eventos sem esperar a ação
  retornar (`src/core/hle/service/nvdrv/devices/nvhost_ctrl.cpp:32–51,203–223`,
  `src/video_core/host1x/syncpoint_manager.cpp:76–89`,
  `src/core/hle/service/kernel_helpers.cpp:71–75`). No fechamento as threads que entregam as cercas seguem
  vivas durante a destruição dos serviços (`src/core/core.cpp:524–552`,
  `src/video_core/fence_manager.h`, `SignalSyncPoint` e `ReleaseThreadFunc`). A rotina de limpar a espera
  também pode produzir `Cancelled` enquanto um callback já iniciado ainda roda
  (`nvhost_ctrl.cpp:288–308`). **Fecha quando** a destruição remover as ações pendentes e esperar toda ação
  iniciada que ainda pode tocar o evento, inclusive após um clear. Eu usaria o guard de ações como barreira de
  encerramento, depois de cancelar as pendentes e antes de soltar o evento, com identificador cuja validade
  sobreviva à retirada da ação. Uma checagem de estado atômico isolada deixa a janela aberta.

- **[B] E1-A-B2 — Encerrar produtores ainda libera mapeamentos usados pelo consumidor.** A Fase 1 mantém
  `DispatchCalls` ativo enquanto fecha serviços e encerra processos. A destruição de `NVDRV` chama
  `CloseSession`, que desmapeia os últimos handles e devolve sua área de SMMU
  (`src/core/core.cpp:532–552`, `src/core/hle/service/nvdrv/nvdrv_interface.cpp:305–310`,
  `src/core/hle/service/nvdrv/core/container.cpp:117–134`, `src/core/hle/service/nvdrv/core/nvmap.cpp:83–113,273–295,328–342`).
  Um GPFIFO já aceito pode buscar suas palavras por um endereço de dispositivo cujo mapeamento acabou de
  sumir (`src/video_core/dma_pusher.cpp:376–389`). `Unmap` zera o endereço físico, `GetPointer` retorna
  nulo nessa entrada e o caminho de página normal em `ReadBlockImpl` passa esse ponteiro para `memcpy`
  (`src/core/device_memory_manager.inc:249–263,354–373`, `src/video_core/memory_manager.cpp:485–514`).
  Manter o `KProcess` vivo ou o `MemoryManager` do canal em `shared_ptr` não mantém o mapeamento.
  **Fecha quando** a entrega definir e implementar a barreira entre parar os produtores e liberar seus
  recursos. Eu fecharia a entrada e aguardaria as threads de serviço, preservaria os donos dos mapeamentos
  enquanto frente/trás/R aposentam ou descartam o trabalho aceito e só então liberaria os recursos que eles
  referenciam. Separar a espera dos produtores da destruição de seus objetos evita reintroduzir E1-B1.

- **[B] E1-A-B3 — Cancelar `WaitHost` pode desfazer a suspensão do fechamento.** O ioctl de fallback segura
  `suspend_guard` via `StallApplication`, dorme em `WaitHost` e chama `UnstallApplication` ao retornar
  (`src/core/hle/service/nvdrv/devices/nvhost_ctrl.cpp:161–169`). A Fase 1 agora provoca esse retorno via
  `CancelWaits` imediatamente antes de chamar `kernel.SuspendEmulation(true)` sem o guard
  (`src/core/core.cpp:300–312,524–538`). Com o jogo em execução, o ioctl pode retomar threads após a
  solicitação de suspensão, enquanto `SuspendEmulation(true)` ainda gira esperando os núcleos saírem dos
  processos. O método depende de serialização externa e só solicita suspensão uma vez
  (`src/core/hle/kernel/kernel.cpp:1213–1255`). **Fecha quando** a suspensão terminal e a retomada do ioctl
  forem serializadas: publicar o fechamento, cancelar as esperas antes de tentar tomar o guard e impedir
  que uma espera cancelada retome o convidado. Conferir o fechamento com o ioctl já estacionado e também
  com o ioctl a caminho de `StallApplication`.

- **[B] E1-A-B4 — O descarte da frente ainda é silencioso.** A frente sai no pedido de stop sem consumir
  `state.queue` e pode sair logo depois de retirar `next`, antes de executá-lo
  (`src/video_core/gpu_thread.cpp:67–76,113–141,176–179,248–254`). Com listas assíncronas enfileiradas
  durante uma partida, o contador `ring` só vê palavras que já chegaram à trás
  (`src/video_core/gpu_split.cpp:194–204`). Um encerramento com zero descartes no resumo pode ter perdido
  listas ainda na frente (`AGENTS.md` 5.1 e compromisso de descarte explícito de 10.7.1).
  **Fecha quando** o fechamento aposentar ou cancelar e contabilizar os comandos aceitos, inclusive o item
  já retirado que ainda não começou. A prova precisa distinguir fila vazia de fila com trabalho abandonado.

**Rodou:** sonda com o `SyncpointManager` real e a vida do evento modelada, quatro asserções. A ação em
`Signalling` continuou após o ramo de destruição liberar o evento no modelo. **Validação pendente:** build
completo e integração em jogo. A validação Windows usa os logs das partidas normais, conforme a decisão
mais recente em `windows-pending.md`.

### 10.13 Relato: delta de E1 Parte A para 10.12 (codador, 2026-11-26; sobre `930cdf5d`)

```text
Item: E1 Parte A, delta de 10.12 (E1-A-B1, B3 e B4; B2 parado). Commits: `930cdf5d..5a17a4f5` (3 commits). Relato: `critical-path-study.md` 10.13.
Harnesses: frame-stats-harness: 518 casos / 1344115 asserções nos três builds (-O2, TSan, ASan+UBSan; 3 casos novos `[session-lifecycle]`); policy-harness: 105 casos / 1690 asserções (seis builds) e as 11 seleções de 1 caso; back-stats-harness: 48 casos / 1278 asserções (seis rodadas); `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `session-lifecycle-mutants.py` 54 de 54 derrubadas por asserção (6 novas: `flush-no-guard`, `cancel-not-sticky`, `unrun-ignores-taken`, `unrun-ignores-queue`, `unrun-keeps-queue`, `summary-front-queue-missing`); controle 0 de 12; controles do executor 11 de 11. À mão: `PopWait` que sempre diz "tirou" derruba o caso de B4.
msvc-check: 8 arquivos, 8 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
Não compilou na nuvem: `core/core.cpp`, `nvhost_ctrl.cpp`, `gpu_thread.cpp` (só `msvc-check`).
Só o Windows confirma: abrir e fechar sem travar nem `0xC0000005`, com `front_queue=` na linha `[SessionLifecycle]`; o fechamento com o ioctl de fallback de `NvHostCtrl` estacionado.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; no laço da thread `GPU`, um booleano em registrador por comando.
Lacunas locais decididas: ver abaixo.
Parei por: E1-A-B2, lacuna de contrato em `src/core/core.cpp`, `ShutdownMainProcess`: mover os resets não move o fim do NVDRV dos jogos nativos e adia a junta de `VSyncThread` para depois da Fase 4 (abaixo).
```

- **E1-A-B2 parado (verificado por leitura).** Os caminhos do NVDRV depois da Fase 4 são seguros: `UnmapMemory`, `InvalidateRegion` e `OnCacheInvalidation` passam por `CatchUpRender`, que volta na hora fora de E e, em E, porque `WaitPlayedSlept` devolve 0 com R parado (`vk_rasterizer.cpp:1488`, `render_thread.h:431–433`); `TextureCache::UnmapMemory` apaga com `FramebufferRemoval::Defer` sem gravar no escalonador (`texture_cache.h:1193`); o resto é só trava de cache. Mas a ordem pedida não fecha o [B]: (1) o NVDRV do jogo nativo (`nvdrv:gsv`, `graphics_supervisor.cpp:2239`) vive só na sessão do `ServerManager` do `am` (`graphics_session.cpp:25–28`) e morre em `kernel.CloseServices()` (`kernel.cpp:211`, `server_manager.cpp:114–120`), ainda na Fase 1; `services.reset()` não o segura. Só os NVDRV registrados por nome (`nvdrv`, `nvdrv:s`, `nvdrv:t`, `nvdrv.cpp:109–117`) vivem até `service_manager.reset()` (`sm.h:103`). (2) `service_manager.reset()` também destrói o `Container` do `vi` e junta `VSyncThread` (`conductor.cpp:41,55–61`); depois da mudança, um `ProcessVsync` em voo em `SetShuttingDown` chega a `RequestComposite` → `TickGPU` (`gpu.cpp:609`) → `PushCommand` (`gpu_thread.cpp:241`) com a thread `GPU` já juntada: comando perdido sem conta e, com a fila cheia, `EmplaceWait` espera para sempre (`bounded_threadsafe_queue.h:87`). (3) `core_timing.ClearPendingEvents()` adiado deixa os eventos de serviço (`NativeViBufferRelease`, `graphics_supervisor.cpp:983`) rodando nas Fases 2 a 4. Fechar pede separar, no kernel, parar as threads de serviço de destruir as sessões (desenho).
- **Desvio (E1-A-B3):** a retomada em `UnstallApplication` olha `terminal_suspend` (`core.cpp:312`), não `is_shutting_down`: o frontend liga este antes de `RequestGameExit` (`src/yuzu/main_window.cpp:2096–2098`), com o jogo ainda precisando rodar para sair. A pausa do relógio que `StallApplication` tomou continua desfeita; só a retomada do convidado cai. `is_shutting_down` já era atômico (`seq_cst`). O cancelamento já era permanente (`waits_cancelled`, `syncpoint_manager.cpp:91–100`) e volta a falso com o `Host1x` novo de cada `Load`; o caso novo só o prova com limite.
- **Lacuna decidida (E1-A-B1):** a barreira no clear só corre quando o estado anterior era `Signalling` (`nvhost_ctrl.cpp:311`): de `Waiting`, o `DeregisterHostAction` já toma o mesmo guard. A ordem de travas é a de antes (`NvEventsLock` → `guard`); a ação não toma `NvEventsLock`.
- **Lacuna decidida (E1-A-B4):** `SPSCQueue::PopWait(T&, stop_token)` passa a devolver se tirou (`bounded_threadsafe_queue.h:46`), para saber se `next` foi tirado sem rodar; os outros chamadores ignoram o valor. O dreno da fila sai da thread `GPU` antes de `split.Stop(true)` (`gpu_thread.cpp:184`).

### 10.14 Adendo de desenho fechado: `E1-A-B2` — separar parada de threads de serviço da destruição de sessões (2026-11-26; sobre `21ee193`)

Resolve os três obstáculos levantados em `10.13` sem reintroduzir `E1-B1` nem tocar em caminho quente:

1. **Separar parada das threads de serviço da destruição das sessões (`nvdrv:gsv` e demais serviços):**
   - `Service::ServerManager::Stop()` (novo, idempotente via `bool m_threads_stopped{false}` em `src/core/hle/service/server_manager.h`, `.cpp`): executa o trecho já existente no topo de `~ServerManager()` (`m_stop_source.request_stop()`, `m_wakeup_event->Signal(m_system.Kernel())`, `m_stopped.Wait()`, `m_threads.clear()`), **sem** destruir `m_servers` nem `m_sessions`. `~ServerManager()` chama `Stop()` primeiro e depois libera `m_servers`, `m_sessions` e eventos.
   - `Kernel::KernelCore::StopServiceThreads()` (novo em `src/core/hle/kernel/kernel.h`, `.cpp`): sob `server_lock`, marca `services_stopping = true` (rejeitado junto com `is_shutting_down` em `KernelCore::RunServer`, `kernel.cpp:1008`) e chama `server->Stop()` em cada item de `server_managers`, mantendo `server_managers` vivo. `KernelCore::CloseServices()` segue fazendo `server_managers.clear()` (agora já com zero threads de serviço rodando).
2. **Parar e juntar `vi::Conductor::VsyncThread` ainda na Fase 1 (sem destruir `service_manager`):**
   - `Service::VI::Conductor::Stop()` (novo, idempotente em `src/core/hle/service/vi/conductor.h`, `.cpp`): faz `UnscheduleEvent(m_event)`, `m_thread.request_stop()`, `m_signal.Set()` e **`m_thread.join()`** se `m_thread.joinable()`. `~Conductor()` chama `Stop()`.
   - `Service::VI::Container::OnTerminate()` (`src/core/hle/service/vi/container.cpp:44`): chama `if (m_conductor) { m_conductor->Stop(); }` **fora de `m_lock`** (evita deadlock com `ComposeOnDisplay`, que toma `m_lock` em `container.cpp:276`), e só depois toma `m_lock`, marca `m_is_shut_down = true` e limpa camadas/displays (`DestroyLayerLocked` só toca `m_surface_flinger`/`m_layers`, não chama `CloseSession`).
   - Em `ShutdownMainProcess()` (`src/core/core.cpp`), **`gpu_core->BeginShutdown()` e `host1x_core->GetSyncpointManager().CancelWaits()` sobem para antes de `stop_event.request_stop()`**: quando `stop_event.request_stop()` dispara o `std::stop_callback` de `VI::LoopProcess` (`vi.cpp:29`) → `Container::OnTerminate()`, qualquer `WaitForComposite()` em `VSyncThread` já está destravado e `VSyncThread` junta ainda na Fase 1, com `GPU` vivo.
3. **Ordem exata em `ShutdownMainProcess()` (`src/core/core.cpp`):**
   - **Fase 1 (`StoppingProducers`):** `debug_service.reset()`, `SetShuttingDown(true)`, `exit_locked/exit_requested=false`, `Common::ADPF::Shutdown()`, captura `(program_id, title)`, `gpu_core->BeginShutdown()`, `CancelWaits()`, **`stop_event.request_stop()`** (junta `VSyncThread`), `core_timing.SyncPause(false)`, `Network::CancelPendingSocketOperations()`, trava `suspend_guard` + `terminal_suspend` + `kernel.SuspendEmulation(true)`, **`kernel.StopServiceThreads()`** (junta todas as threads de serviço mantendo sessões e mapeamentos SMMU/nvmap vivos), `kernel.ShutdownCores()`, `cpu_manager.Shutdown()`, `fs_controller.Reset()`, `cheat_engine.reset()`, **`core_timing.ClearPendingEvents()`** (permanece na Fase 1: zero eventos de tempo como `NativeViBufferRelease` disparam nas Fases 2–4), `audio_core.reset()`, `is_powered_on = false`.
   - **Fases 2–4:** inalteradas (`StopFrontAndBack` → `ClearPendingActions` → `ClearFrontBack` → `StopRenderAndFences` → `DrainWorker`). Durante todas elas, zero produtores estão vivos e os donos de mapeamento (`NVDRV`, `nvdrv:gsv`, `vi::SharedBufferManager`) seguem intactos.
   - **Pós-Fase 4, antes de `gpu_core.reset()`:** **`kernel.CloseServices()`**, **`services.reset()`**, **`service_manager.reset()`** (destrói `nvdrv:gsv`, `nvdrv*` e `vi::Container`, desmapeando SMMU/nvmap com todas as threads de GPU já paradas e `gpu_core`/`host1x_core`/`kernel` ainda vivos), seguido de `app_loader.reset()`, `gpu_core.reset()`, `host1x_core.reset()`, ..., `kernel.Shutdown()`.
4. **Verificação:** `msvc-check` (0 achados) nos arquivos tocados (`server_manager.*`, `kernel.*`, `conductor.*`, `container.cpp`, `core.cpp`) + caso puro em `session_lifecycle.cpp` cobrindo a barreira (serviços/sessões destruídos só após Fase 4, depois de produtores parados na Fase 1) com mutante dedicado no `session-lifecycle-mutants.py`.


### 10.15 Relato: fechamento de E1-A-B2 (codador, 2026-11-26; sobre `81694392`)

```text
Item: E1 Parte A, E1-A-B2 (10.14, passos 1 e 2; passo 3 parado). Commits: `81694392..` (5 commits; o último é este relato). Relato: `critical-path-study.md` 10.15.
Harnesses: frame-stats-harness: 522 casos / 1344141 asserções nos três builds (-O2, TSan, ASan+UBSan; 4 casos novos `[service-stop]`); policy-harness: 105 casos / 1690 asserções (seis builds) e as seleções de 1 caso; `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `service-stop-mutants.py` 7 de 7 derrubadas por asserção, controle 0 de 4; `session-lifecycle-mutants.py` 54 de 54 (header não tocado).
msvc-check: 10 arquivos, 10 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
Não compilou na nuvem: `core.cpp`, `kernel.cpp`, `server_manager.cpp`, `conductor.cpp`, `container.cpp` (só `msvc-check`).
Só o Windows confirma: abrir e fechar (`quit` e menu) sem travar nem `0xC0000005`, com `VSyncThread` juntada no pedido de parada; nenhuma linha `[SessionLifecycle] a service server asked to run after...` numa partida normal.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; só o encerramento.
Lacunas locais decididas: ver abaixo.
Parei por: lacuna de contrato em `src/core/core.cpp`, `ShutdownMainProcess`: as sessões de áudio não sobrevivem a `audio_core.reset()` na Fase 1 (abaixo); `CloseServices`, `services.reset` e `service_manager.reset` ficam na Fase 1.
```

- **Parado no passo 3 (verificado por leitura).** O `IAudioRendererManager` (porta `audren:u`, `audio.cpp:261–262`) é dono do `AudioCore::Renderer::Manager` (`audio_renderer_manager.h:36`), cujo `SystemManager` guarda uma referência ao renderizador do ADSP de `audio_core` (`system_manager.cpp:19`) e roda a thread `AudioRenderSystemManager` com `Signal`/`Wait` nele (`system_manager.cpp:29–40`). Com `CloseServices` depois da Fase 4 e `audio_core.reset()` na Fase 1 (10.14, passo 3), essa thread usa o ADSP destruído, e o destrutor das sessões depois da Fase 4 também: `~IAudioRenderer` → `Finalize` → `System::Stop` espera `terminate_event` (`audio_renderer.cpp:47–51`, `renderer/system.cpp:439–448`), que só a thread do `SystemManager` sinaliza (`renderer/system.cpp:631`), e `SystemManager::Stop` chama `audio_renderer.Stop()` (`system_manager.cpp:52–58`); `~IAudioOut` → `Free`/`Finalize` chega ao `output_sink` de `audio_core` (`audio_out_system.cpp:42–45`, `audio_core.cpp:42`). Manter a ordem antiga nesse ponto (`audio_core.reset()` depois de `CloseServices`) deixa vivas nas Fases 2 a 4 o ADSP e o `SystemManager`, e o ADSP chega à frente da GPU: `CaptureCommand` grava a memória do convidado com `Write32` (`capture.cpp:25–27`) → `Write<T>` → `HandleRasterizerWrite` (`memory.cpp:817`) → `InvalidateGPUMemory` → `GPU::InvalidateRegion` (`memory.cpp:1079`) → `TickGPU`/`WaitForSyncOperation` (`gpu.cpp:546–551`) com a thread `GPU` juntada; e lê memória de processo já terminado em `ShutdownCores`. Fechar pede desenho: parar o processamento de áudio na Fase 1 sem destruir as sessões (o `SystemManager` é da sessão, o ADSP é de `audio_core`).
- **Conferência 1 (quem chama a frente entre a Fase 1 e a 2), verificado por leitura.** `PushGPUEntries` (`nvhost_gpu.cpp:436–462`), `RequestComposite`/`WaitForComposite` (`nvdisp_disp0.cpp:101,109`): threads de serviço (`nvservices`, `am` para `nvdrv:gsv`), paradas por `StopServiceThreads` (`core.cpp:554`), e `VSyncThread` (`hardware_composer.cpp:80`), juntada por `Conductor::Stop` no pedido de parada (`core.cpp:539`, `container.cpp:48`); em núcleo único a composição é evento do `CoreTiming`, retirado com espera em `Conductor::Stop` (`conductor.cpp:63`). `InvalidateRegion`/`GetAppletCaptureBuffer` do `vi` (`shared_buffer_manager.cpp:249,525`) e do decodificador nativo (`native_video_decoder.cpp:570,651`, em `PumpOutput`, na thread do `am`): serviço. `OnCPURead`/`InvalidateGPUMemory` (`memory.cpp:895,921,1079`): núcleos (`cpu_manager.Shutdown`, `core.cpp:558`), serviço e áudio (`audio_core.reset`, `core.cpp:564`, com as sessões já destruídas). Incremento de syncpoint fora da GPU: `native_video_decoder.cpp:133,687` (serviço). Eventos de serviço do `CoreTiming`: `ClearPendingEvents` (`core.cpp:563`). Threads de sessão que sobreviveriam ao passo 3 sem tocar a frente: `NativeVideoDecode` (`native_video_decoder.cpp:470–492`, só decodifica), `TimeWorker` (`glue/time/worker.cpp:125`), trabalhadores do `nifm` e do `nim`. Lacuna só a de áudio, acima.
- **Conferência 2 (sessões depois da Fase 4):** os caminhos do 10.13 continuam (`DeviceMemoryManager::Unmap` → `device_inter->InvalidateRegion` é o rasterizador direto, `device_memory_manager.inc:253`, `gpu.cpp:190`; `~nvhost_gpu` só libera eventos e syncpoint, `nvhost_gpu.cpp:53–58`). Não exercido: as sessões seguem destruídas na Fase 1.
- **Conferência 3 (`StopServiceThreads` sem deadlock):** `WaitHost`/`WaitGuest` liberados por `CancelWaits` (`core.cpp:537`), agora antes do pedido de parada; `WaitForComposite` e `WaitForSyncOperation` por `BeginShutdown` (`gpu.cpp:392–402,643–652`); `PushCommand` com fila cheia: a thread `GPU` consome até a Fase 2. Resíduo de antes, não novo: um `DequeueBuffer` bloqueado (`buffer_queue_producer.cpp:220`) só a composição libera; `Container::OnTerminate` não abandona a fila (`surface_flinger.cpp:152–155`), e a `VSyncThread` já saía no primeiro despertar com `IsShuttingDown` (`conductor.cpp:99–103`), então o `CloseServices` de antes tinha a mesma espera.
- **Lacuna decidida:** servidor recusado (`kernel.cpp:1036–1044`) marca `MarkRefused` e o destrutor não espera um laço que nunca rodou (antes, a recusa por `is_shutting_down` deixava a thread presa no `~ServerManager`). A recusa por `is_shutting_down` também fecha a admissão e conta; `Initialize` abre de novo (`kernel.cpp:96`). A segunda chamada de `StopOnce` espera a primeira terminar (mutex), não volta antes.
- **Desvio:** `ADPF::Shutdown()` fica depois do pedido de parada (ordem antiga), não antes como lista 10.14: a `VSyncThread` chama `ADPF::SetTargetWorkDuration` até ser juntada. A ordem B3 se mantém: `terminal_suspend` (`core.cpp:533`) antes de `CancelWaits` (`core.cpp:537`), ambos antes de tomar `suspend_guard`.

### 10.16 Adendo de desenho fechado: `E1-A-B2` passo 3 — parar áudio na Fase 1 e destruir sessões + `audio_core` pós-Fase 4 (2026-11-26; sobre `6a381b5`)

Fecha a lacuna de áudio de `10.15` no mesmo molde de `VI::LoopProcess` (`vi.cpp:29`), liberando a descida de `CloseServices()`, `services.reset()` e `service_manager.reset()` para pós-Fase 4:

1. **Parar `AudioRenderSystemManager` e `ADSP::AudioRenderer` na Fase 1 (sem destruir as sessões):**
   - `Service::Audio::LoopProcess(Core::System& system, std::stop_token token)` (`src/core/hle/service/audio/audio.cpp:239`, `audio.h`, `services.cpp:92` — passa `token` como `VI::LoopProcess` já faz): registra `std::stop_callback cb(token, [audio_renderer] { audio_renderer->Stop(); });` (só `audren:u` / `aud:u`, compartilhado por `audio_renderer`, possui `AudioCore::Renderer::Manager`; `ForApplet` e `ForDebugger` são stubs).
   - `IAudioRendererManager::Stop()` (`audio_renderer_manager.h`, `.cpp`): encaminha para `if (impl) { impl->Stop(); }` (`Manager::Stop()` → `SystemManager::Stop()`).
   - `AudioCore::Renderer::SystemManager::Stop()` (`src/audio_core/renderer/system_manager.h`, `.cpp`): idempotente e serializado sob `mutex2` (mesma trava de `Add`/`Remove`; a thread `AudioRenderSystemManager` só toma `mutex1`, nunca `mutex2`, logo sem deadlock): marca `stopped = true` (`Add()` passa a recusar novos sistemas com `return false;` quando `stopped`), se `active` desliga `active = false`, faz `thread.request_stop()`, `thread.join()`, `audio_renderer.Stop()` (junta `ADSP::AudioRenderer::main_thread` e fecha streams, `audio_renderer.cpp:44–65`); em seguida, sob `mutex1`, chama `system->NotifyTerminated()` (`terminate_event.Set()` em `AudioCore::Renderer::System`) para cada `System*` ainda em `systems`. Assim, quando `~IAudioRenderer` → `Finalize()` → `System::Stop()` rodar pós-Fase 4, `terminate_event.Wait()` (`renderer/system.cpp:447`) retorna na hora sem travar.
2. **Parar `AudioManager` na Fase 1, destruir `audio_core` pós-Fase 4:**
   - Na **Fase 1** (`src/core/core.cpp`), após `kernel.StopServiceThreads()`, `kernel.ShutdownCores()`, `cpu_manager.Shutdown()` e `core_timing.ClearPendingEvents()`, chama **`audio_core->Shutdown()`** (já existe e é idempotente: junta a thread `AudioManager`, `audio_manager.cpp:37–43`), mantendo o objeto `audio_core` vivo (`output_sink`, `input_sink` e `ADSP::OpusDecoder`, que só responde a chamadas `hwopus` já paradas em `StopServiceThreads` e é usado no destrutor das sessões `hwopus`).
   - Resultado no fim da Fase 1 (`is_powered_on = false`): **zero threads produtoras vivas** (`CPUCore_N`, threads de serviço, `VSyncThread`, `AudioRenderSystemManager`, `ADSP::AudioRenderer`, `AudioManager` e eventos de `CoreTiming` todos parados com `GPU` e processos ainda vivos — zero escrita de `ADSP` na memória do convidado durante Fases 2–4).
3. **Destruição das sessões e `audio_core` pós-Fase 4 (`src/core/core.cpp`, após `DrainWorker` e antes de `gpu_core.reset()`):**
   - Ordem exata: **`kernel.CloseServices()`** → **`services.reset()`** → **`service_manager.reset()`** → **`audio_core.reset()`** → `app_loader.reset()` → `gpu_core.reset()` → `host1x_core.reset()` → ... → `kernel.Shutdown()`.
   - Durante `CloseServices()` / `service_manager.reset()`: todas as threads de GPU estão mortas (elimina `E1-A-B2`, SMMU/nvmap sem corrida com `DmaPusher`), enquanto `gpu_core`, `host1x_core`, `kernel` e `audio_core` (sinks + `OpusDecoder`) seguem vivos para os destrutores das sessões (`nvdrv:gsv`, `IAudioRenderer`, `IAudioOut`, `IAudioIn`, `OpusDecoder`).
4. **Verificação:** `msvc-check` (0 achados) nos arquivos tocados (`system_manager.*`, `renderer/system.*`, `audio_renderer_manager.*`, `audio.*`, `services.cpp`, `core.cpp`) + caso puro em `src/tests/core/service_stop.cpp` cobrindo parada idempotente de `Stop` com recusa de novo registro e despertar de `terminate_event` antes da destruição pós-Fase 4, com mutantes dedicados em `service-stop-mutants.py`.


### 10.17 Relato: passo 3 de E1-A-B2 (codador, 2026-11-26; sobre `66559872`)

```text
Item: E1 Parte A, E1-A-B2 (10.16, passo 3 de 10.14). Commits: `66559872..` (4 commits; o último é este relato). Relato: `critical-path-study.md` 10.17.
Harnesses: frame-stats-harness: 525 casos / 1344164 asserções nos três builds (-O2, TSan, ASan+UBSan; 3 casos novos `[service-stop]`); policy-harness: 105 casos / 1690 asserções (seis builds) e as seleções de 1 caso; `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `service-stop-mutants.py` 16 de 16 derrubadas por asserção (9 novas: `terminate-not-sticky`, `reset-clears-terminate`, `terminate-no-notify`, `wait-ignores-terminate`, `set-not-consumed`, `registry-every-time`, `registry-no-close`, `registry-no-terminate`, `registry-terminate-first`); `session-lifecycle-mutants.py` 54 de 54 (header não tocado).
msvc-check: 15 arquivos, 15 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
Não compilou na nuvem: `core.cpp`, `system_manager.cpp`, `renderer/system.cpp`, `audio.cpp`, `audio_renderer_manager.cpp`, `services.cpp`, `nvhost_ctrl.cpp` (só `msvc-check`); o `SystemManager` real não monta em harness (precisa de `Core::System`): o caso da ordem é um modelo com a admissão, a trava e o `StopRegistry` reais.
Só o Windows confirma: abrir e fechar (`quit` e menu) sem travar nem `0xC0000005`, com som tocando ao fechar; a linha `[SessionLifecycle] audio renderer manager stopped, N render system(s) still registered` uma vez por partida, e nenhuma `audio render system refused` numa partida normal.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; no ciclo do áudio (~200 Hz), o `Reset` do `terminate_event` toma uma trava como o `Common::Event` já tomava.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Lacuna decidida (fim sticky):** `terminate_event` virou `Core::TerminateLatch` (`service_stop.h`), com `Set`/`Reset`/`Wait` do `Common::Event` (auto-reset) e `Terminate` permanente. Um `Set` só (10.16) seria consumido pelo primeiro `System::Stop`; um segundo (`Start` e `Stop` de novo entre o pedido de parada e `StopServiceThreads`, ou o destrutor depois da Fase 4) esperaria para sempre (`common/thread.h:31–35`).
- **Lacuna decidida (parada de `Remove`):** o corpo antigo de `SystemManager::Stop` virou `StopThreadsUnsafe` (`system_manager.cpp:65`), que `Remove` chama sob `mutex2` (`:108`) sem fechar a admissão: chamar o `Stop` novo ali travaria no próprio `mutex2`. A ordem do fechamento é `Core::StopRegistry` (`service_stop.h`): fecha a admissão, junta as threads, avisa os sistemas registrados.
- **Desvio de forma:** `Audio::LoopProcess` sai do laço sem token em `services.cpp` e sobe antes dele (`services.cpp:90`), mantendo a ordem de partida dos processos.
- **Conferência 1 (threads de `audio_core`), verificado por leitura.** `AudioRenderSystemManager` e `DSP_AudioRenderer_Main`: param no pedido de parada (`core.cpp:541` → `audio.cpp:275` → `system_manager.cpp:45–63`; `audio_renderer.cpp:44–65` junta a thread e fecha os streams do renderizador). `AudioManager` (libera e registra buffers de `AudioOut`/`AudioIn`: memória do convidado e `KEvent`): junta em `audio_core->Shutdown()` (`core.cpp:567`, `audio_manager.cpp:37–43`), depois de `ClearPendingEvents` (`core.cpp:562`), que tira o `AudioOutSampleTick` (`device_session.cpp:25,74`) e o temporizador do `audsmx:u`. Ficam vivas nas Fases 2 a 4: as threads de callback dos streams de `AudioOut`/`AudioIn`/`audsmx:u` (cubeb `cubeb_sink.cpp:169–187`, SDL `sdl3_sink.cpp:184–222`), que só tocam a fila do host e devolvem silêncio com `IsShuttingDown` (`sink_stream.cpp:122,174–183`), sem memória do convidado, evento do kernel nem GPU; e `DSP_OpusDecoder_Init/Main` (`opus_decoder.cpp:67–90`), parada no mailbox, que só responde ao `hwopus` (threads juntas) e ao destrutor das sessões, com buffer do host. Correção de passagem: antes, as sessões morriam com a `AudioManager` viva, cujo callback aponta para o `AudioOut::Manager` da sessão; agora ela junta antes.
- **Conferência 2 (threads vivas do fim da Fase 1 à Fase 4), verificado por leitura.** As da GPU (consumidoras, paradas nas Fases 2 a 4); as de áudio acima; as de sessão que agora vivem até depois da Fase 4: `NativeVideoDecode` (`native_video_decoder.cpp:470–492`, só decodifica), `TimeWorker` (`glue/time/worker.cpp:125–200`, eventos do kernel e alarmes), trabalhadores do `nifm` (`nifm.cpp:311–329`) e do `nim` (`nim.cpp:115–125`), que sinalizam `KEvent` com o kernel vivo; nenhuma chama `PushGPUEntries`, `RequestComposite`, `InvalidateRegion` da GPU nem escreve memória do convidado. Resíduo de antes, não novo: o processo de host de cada `LoopProcess` (thread solta) desmonta os locais depois de `StopServiceThreads` sem que ninguém o espere (`am.cpp:17–29`: `EventObserver`, `ButtonPoller`, `WindowSystem`); não chega à frente da GPU.
- **Conferência 3 (destrutores depois da Fase 4), verificado por leitura.** NVDRV/`nvdrv:gsv`: o caminho do 10.13 (`device_memory_manager.inc:253` → `vk_rasterizer.cpp:3826` → `CatchUpRender` com R parado); `~nvhost_ctrl` acha as listas de ações vazias (`ClearPendingActions` na Fase 2, `syncpoint_manager.cpp:108–122`) e não compara iterador (`:44`). `~IAudioRenderer` → `System::Finalize` → `Stop`: `terminate_event` já terminado (`system.cpp:447,452`); `PoolMapper::Unmap` não toca memória (`pool_mapper.cpp:154–166`); `Remove` acha a thread parada (`system_manager.cpp:108`). `~IAudioOut`/`~IAudioIn` → `System::Stop` → `ReleaseBuffers`: o `AudioIn` escreve com `WriteBlockUnsafe` (`device_session.cpp:115`), sem `HandleRasterizerWrite` (`memory.cpp:343–351`); `UnscheduleEvent` com o `CoreTiming` vivo. `OpusDecoder` (`opus/decoder.cpp:29–34`) com o ADSP de `audio_core` vivo. `vi`: `Conductor` já junto (`container.cpp:44–58`), `~SurfaceFlinger` só fecha o fd (`surface_flinger.cpp:27`); nenhum destrutor apresenta.
- **Conferência 4 (travas), verificado por leitura.** A thread `AudioRenderSystemManager` só toma `mutex1` (`system_manager.cpp:34`) e a trava do `System`; `Stop` toma `mutex2` e depois `mutex1`, a ordem de `Add`/`Remove` (`:75,89,98,100`). O callback roda na thread que chama `request_stop` (a de `ShutdownMainProcess`), antes de `StopServiceThreads` (`core.cpp:541,556`): um `Add`/`Remove` de serviço espera o `mutex2` e então acha a admissão fechada ou a thread parada; um `System::Stop` de serviço parado no `Wait` não segura `mutex2` (`renderer/audio_renderer.cpp:38–47`: `system.Finalize` antes de `RemoveSystem`) e acorda pelo `Terminate`. Um servidor de áudio recusado não registra o callback, e não tem sessão.
- **Não reproduzido nem medido:** nada roda o encerramento na nuvem.

### 10.18 Parecer dos deltas de E1 Parte A sobre `12da0234` (revisor, 2026-11-26)

A revisão confirmou a correção de dois problemas: o fechamento mantém o jogo suspenso e registra os comandos da frente descartados.

Ainda há dois problemas a resolver antes de aprovar o encerramento:

- **Cancelamento de notificações.** Uma notificação cancelada pode apagar outra espera que ainda está ativa. A revisão confirmou a perda de uma notificação em uma sonda. O jogo pode ficar esperando por um aviso que nunca chega.
- **Memória gráfica ao fechar.** O fechamento em lote já espera a GPU. Uma sessão que termina sozinha ou uma liberação programada ainda pode devolver memória que a GPU está usando e causar uma falha ao fechar. A memória precisa continuar disponível até a GPU terminar, inclusive nesses dois casos.

A confirmação em jogo segue pelos logs das partidas normais.

### 10.19 Adendo de desenho fechado: `E1-A-B2` — adiamento nos dois pontos de desmapeamento nas Fases 1–4 (2026-11-26; sobre `d6b0bc5`)

Fecha `E1-A-B2` (de `10.18`) nos **dois pontos de convergência** em vez de perseguir cada produtor de desmapeamento (fechamento de sessão por IPC, timer `GpuMemoryRelease`, limpeza no `vi::OnTerminate` ou futuros caminhos), mantendo intacto tudo o que já entrou em `10.14`–`10.17`:

1. **Janela e sinal de adiamento (`VideoCommon::SessionLifecycle` em `src/video_core/session_lifecycle.h`):**
   - Flag atômica `defer_unmaps` (`std::atomic<bool>`, `memory_order_acquire`/`release`): ligada na **entrada da Fase 1** (`BeginUnmapDeferral`, antes de `BeginShutdown`/`CancelWaits`/`request_stop`) e desligada **logo após o `DrainWorker()` da Fase 4** (`EndUnmapDeferral`), **antes** de `kernel.CloseServices()`. Fora do shutdown (`Running`), é uma única carga atômica falsa (sem trava nem alocação; os dois pontos já são caminho frio de `Unmap`/`Free`).
   - Novo contador de descarte/adiamento `SessionDiscard::DeferredUnmaps` impresso no resumo `[SessionLifecycle]`.
2. **Os dois pontos de convergência e a fila FIFO (`Core::DeferredUnmapQueue` em `src/core/service_stop.h` ou header puro dedicado):**
   - **SMMU (`DeviceMemoryManager` em `src/core/device_memory_manager.h`, `.inc`; instância única em `host1x_core->MemoryManager()`):**
     - `Unmap(DAddr, size_t)`, `Free(DAddr, size_t)` e `UnregisterProcess(Asid)` (`device_memory_manager.inc:203, 250, 563`): se `SessionLifecycle::Current().IsDeferringUnmaps()` for `true`, enfileiram `{Kind::Unmap | Kind::Free | Kind::UnregisterProcess, addr, size, asid}` numa **única fila FIFO** protegida por `deferred_unmap_mutex` (trava própria, nunca aninhada com `mapping_guard`), incrementam `DeferredUnmaps` e retornam mantendo as tabelas físicas (`tracked_entries`, `compressed_device_addr`, `registered_processes`) e o alocador intactos.
     - **Por que `UnregisterProcess` entra na mesma fila:** um `CloseSession` por IPC na Fase 1 zera `registered_processes[asid.id]` (`device_memory_manager.inc:564`), o que quebraria `UpdatePagesCachedCount`/`ExtractCPUBacking` ainda em curso na GPU; na mesma FIFO, respeita a ordem exata **`Unmap → Free → UnregisterProcess`**.
     - **Por que releitura na mesma faixa é segura durante Fases 1–4:** como `Free` também é adiado, o alocador nunca devolve nem reutiliza a mesma faixa `DAddr` durante o fechamento; e já estamos em `ShutdownMainProcess` (núcleos sendo suspensos na Fase 1), logo nenhum código da sessão depende de causar fault numa página recém-desmapeada.
   - **VA da GPU (`Tegra::MemoryManager::Unmap(GPUVAddr, size_t)` em `src/video_core/memory_manager.h`, `.cpp`; cobre `nvhost_as_gpu` e `host1x.gmmu_manager`):**
     - Se `IsDeferringUnmaps()` for `true`, enfileira `{gpu_addr, size}` no `deferred_unmaps` **do próprio `MemoryManager`** (sob sua trava própria, sem tocar `page_table`/`big_page_table_dev`/`kind_map`), incrementa `DeferredUnmaps` e retorna mantendo a tradução válida. Se um `MemoryManager` de AS for destruído antes do dreno (ninguém mais o referencia), o próprio destrutor libera suas tabelas sem ponteiro solto; os ainda referenciados por canais seguem vivos até `gpu_core.reset()`.
     - Se um `Map` na Fase 1 sobrescrever um `GPUVAddr` cujo `Unmap` foi adiado, o `Map` grava a nova entrada normalmente e o `Unmap` adiado só roda após a Fase 4, com todas as threads da GPU mortas.
3. **Dreno pós-Fase 4 (em `ShutdownMainProcess`, logo após `DrainWorker()` e antes de `kernel.CloseServices()`):**
   - `lifecycle.EndUnmapDeferral()` → (a) `host1x_core->gmmu_manager.DrainDeferredUnmaps()` + `gpu_core->DrainChannelUnmaps()` (esvazia `Tegra::MemoryManager::Unmap` dos canais vivos) → (b) `host1x_core->MemoryManager().DrainDeferredUnmaps()` (esvazia a FIFO da SMMU em ordem estrita `Unmap → Free → UnregisterProcess`, trocando o vetor sob `deferred_unmap_mutex` e executando fora da trava).
   - **Idempotência:** a troca esvazia a fila na primeira chamada; segunda chamada é no-op (executa cada limpeza **exatamente uma vez**). Como todas as threads da GPU já estão paradas (Fases 2–4 concluídas), as chamadas a `device_inter->InvalidateRegion` dentro de `Unmap` rodam no mesmo estado já verificado seguro em `10.13` (`CatchUpRender` retorna na hora com R parado).
4. **Verificação (teste do revisor + nuvem):**
   - Teste puro em `frame-stats-harness` (`-O2`, TSan, ASan+UBSan + mutantes dedicados): (a) prende uma lista com o backing vivo, entra na Fase 1 (`BeginUnmapDeferral`), dispara um fechamento de sessão por IPC (`Unmap` + `Free` + `UnregisterProcess`) e um timer (`Unmap` + `Free`) antes da barreira → valida que a tradução continua devolvendo o backing válido, o alocador não liberou a faixa e `DeferredUnmaps` contou todos os pedidos; (b) passa a barreira (`EndUnmapDeferral` + `Drain`) → valida ordem estrita `Unmap → Free → UnregisterProcess`, tradução agora limpa, faixa liberada e idempotência num segundo `Drain` (limpeza roda 1×); (c) fora do shutdown (`Running`), `Unmap`/`Free` executam imediatamente sem enfileirar; (d) teste concorrente TSan de tradução simultânea a `Unmap`/`Free` adiados.
   - `sh tools/msvc-check/run.sh <base>` com 0 achados nos arquivos tocados.

### 10.20 Relato: IDs estáveis nas ações de syncpoint (E1-A-B1 de 10.18) (codador, 2026-11-26; sobre `d6b0bc57`)

```text
Item: E1 Parte A, delta de E1-A-B1 (10.18). Commits: `d6b0bc57..` (2 commits: código e relato). Relato: `critical-path-study.md` 10.20.
Harnesses: frame-stats-harness: 527 casos / 1344178 asserções nos três builds (-O2, TSan, ASan+UBSan; 2 casos novos `[session-lifecycle]`); `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `session-lifecycle-mutants.py`, os 15 do `SyncpointManager` derrubados por asserção (5 novos: `deregister-any-id`, `action-id-not-advanced`, `handle-without-id`, `deregister-keeps-action`, `deregister-reports-absent-found`); controle 0 de 14; controles do executor 11 de 11.
msvc-check: 3 arquivos, 3 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
Não compilou na nuvem: nenhum arquivo tocado; os chamadores `nvhost_ctrl.cpp` e `gpu.cpp` ficam iguais e não compilam na nuvem.
Só o Windows confirma: a espera do convidado num evento de `NvHostCtrl` não se perde ao cancelar; encerramento sem travar.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; no registro, um `u64` a mais por ação sob o guard; `Increment` igual.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Teste falha sem a correção (verificado):** os dois casos novos `[session-lifecycle]` contra `syncpoint_manager.{h,cpp}` de `d6b0bc57` (o teste com `Deregister*` sem o retorno): em `-O2` a ação B não roda depois de cancelar o handle de A, no host e no convidado (2 asserções); com `-D_GLIBCXX_DEBUG` aborta em "attempt to compare a dereferenceable (start-of-sequence) iterator". Com a correção, 14 casos / 239 asserções passam em `-O2` e em `-D_GLIBCXX_DEBUG`.
- **Lacuna decidida:** `ActionHandle` leva só o ID (o syncpoint segue no argumento de `Deregister*Action`, como antes); ID 0 não nomeia ação (rodou no registro ou foi zerada). `Deregister*Action` devolve se achou; os chamadores ignoram. O guard é tomado mesmo com ID 0, porque o ramo `Waiting` de `nvhost_ctrl` usa essa aquisição como barreira (10.13).
- **Chamadores (verificado por leitura):** `nvhost_ctrl.cpp` (destrutor, `IocCtrlEventWait`, `IocCtrlClearEventWait`) e `nvhost_ctrl.h` (`wait_handle{}`, `= {}`) compilam sem mudança com o tipo novo; `gpu.cpp` (`RegisterGuestAction` do Composite) ignora o handle. `am` não usa a API diretamente.

### 10.21 Relato: adiamento dos desmapeamentos (E1-A-B2, 10.19) (codador, 2026-11-26; sobre `1a9a0dd4`)

```text
Item: E1 Parte A, E1-A-B2 de 10.18 pelo adendo 10.19. Commits: `1a9a0dd4..` (5 commits; o último é este relato). Relato: `critical-path-study.md` 10.21.
Harnesses: frame-stats-harness: 534 casos / 1344319 asserções nos três builds (-O2, TSan, ASan+UBSan; 7 casos novos `[session-lifecycle]`); command-list-harness (inclui o `memory_manager.h` real): saída 0, com o fmt 12 da pasta do `msvc-check`; memory-tracker-harness: 40 casos nos dois builds e 1 no de TSan (não cobre o `DeviceMemoryManager`); policy-harness: 105 casos / 1690 asserções (seis builds) e as seleções de 1 caso; `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `session-lifecycle-mutants.py` 74 de 74 derrubadas por asserção (15 novas, abaixo); controle 0 de 21; controles do executor 11 de 11; `service-stop-mutants.py` 16 de 16 (não tocado). A correção ausente (`defer-never`) derruba 6 casos.
msvc-check: 8 arquivos, 7 verificados, 0 parciais, 1 não verificado (`device_memory_manager.inc`; o incluidor `gpu_device_memory_manager.cpp` com `--all-lines`: 0 achados), 0 falhas, 0 achados.
Não compilou na nuvem: `core/core.cpp`, `video_core/memory_manager.cpp`, `device_memory_manager.inc` (só `msvc-check`); `storage-cache-harness` já não compila na base (`NoteGuestWrite`, `read_back_async`, `SynchronizeAndMarkStorageBinding`), e o extrato novo de `UnmapNow` não aparece entre os erros.
Só o Windows confirma: fechar (`quit` e menu) sem `0xC0000005` com lista em voo; `deferred_unmaps=` e `dropped_unmaps=` na linha `[SessionLifecycle]` com `violations=0`; havendo adiados, a linha `unmaps held since phase 1 ran after phase 4`.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado. Fora do fechamento, cada `Unmap`/`Free`/`UnregisterProcess` da SMMU e cada `Unmap` do VA da GPU leem um ponteiro e fazem uma carga acquire de um booleano (um `mov` no x86) e um desvio; criar ou destruir um `Tegra::MemoryManager` toma a trava da lista de donos.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Testes (modelos):** os modelos da SMMU e do VA da GPU usam a fila, a lista de donos e a janela reais; as classes reais precisam do kernel e do rasterizador. Casos: (a) sessão fechada por IPC na Fase 1; (b) timer numa thread na Fase 1. Nos dois, a tradução e a faixa do alocador valem até o dreno, a ordem é `gpu-unmap → unmap → free → unregister` e o segundo dreno não roda nada. (c) Fora do fechamento nada fica retido, e `BeginUnmapDeferral` fora da Fase 1 é recusado e contado. (d) Janela fechada na Fase 2 ou esquecida aberta: contada. (e) `Map` sobre `Unmap` retido. (f) Dois espaços de endereço vivos drenados; um destruído antes conta em `dropped_unmaps`. (g) A thread GPU lê a lista enquanto serviço e timer fecham juntos (TSan).
- **Mutantes novos:** `unmap-window-any-state`, `unmap-window-not-opened`, `unmap-window-not-closed`, `unmap-window-end-silent`, `unmap-window-left-open`, `summary-deferred-missing`, `defer-never`, `defer-uncounted`, `defer-held-but-run`, `drain-keeps-queue`, `drain-reversed`, `drain-runs-none`, `dropped-uncounted`, `owners-remove-noop`, `owners-drain-first-only`. Sem mutante: a releitura da janela sob a trava em `Defer`; só uma corrida com o fechamento a derruba.
- **Lacuna decidida (dreno do VA da GPU):** em vez de `gmmu_manager.DrainDeferredUnmaps()` mais `gpu_core->DrainChannelUnmaps()`, cada `Tegra::MemoryManager` entra numa lista de donos ao nascer e sai ao morrer (`DeferredUnmapOwners`, `memory_manager.cpp`). O dreno é estático. Os canais não alcançam um espaço de endereço sem canal ligado, que vive até `CloseServices` e perderia os pedidos. O que morre antes do dreno leva os pedidos com as tabelas, contado em `dropped_unmaps`.
- **Lacuna decidida (janela):** `EndUnmapDeferral` fora da Fase 4 conta violação e fecha mesmo assim (comportamento antigo). `Shutdown` que termina com a janela aberta conta violação e fecha; os pedidos ficam na fila.
- **Lacuna decidida (dreno):** os pedidos rodam pelos corpos (`UnmapNow`, `FreeNow`, `UnregisterProcessNow`), não pelas entradas. A janela fecha antes da troca da fila, e `Defer` relê a janela sob a trava. Assim, um pedido que corre com o fechamento roda na hora ou entra no dreno.
- **Conferência 1, verificado por leitura:** IPC `nvdrv_interface.cpp:305–309` → `container.cpp:117–134` (`UnmapAllHandles` → `nvmap.cpp:83–113`: `gmmu_manager.Unmap` `:92`, `smmu.Unmap`/`Free` `:104–105`, `mapper->Unmap` `:111` → `heap_mapper.cpp:70`; `mapper.reset()` → `heap_mapper.cpp:34`; `smmu.Free` `:129`; `UnregisterProcess` `:133`). `~IGpuWorker` (`gpu_session.cpp:69–91`) → `UnmapNative4K` → `FreeSpace` → `gmmu->Unmap` `nvhost_as_gpu.cpp:426`, `FreeHandle`, `CloseSession`. Timer: `FinishRelease` → `FreeHandle` → `UnmapHandle` (`nvmap.cpp:292`). `vi`: `~GraphicBuffer` (`graphic_buffer.cpp:33–37`) → `FreeHandle`. `nvhost_as_gpu.cpp:400,426,743` → `Tegra::MemoryManager::Unmap`. Achados a mais, todos cobertos: o despejo da fila em `PinHandle` (`nvmap.cpp:211–221`) passa por `UnmapHandle`; `rasterizer->UnmapMemory` só sai de `MemoryManager::Unmap`; `ReleaseChannel` não desmapeia (`gpu.cpp:183–185`).
- **Conferência 1, não coberto (comportamento antigo mantido):** a liberação de um mapeamento esparso faz `gmmu->MapSparse` em vez de `Unmap` (`nvhost_as_gpu.cpp:396–397,739–740`; `FreeMappingLocked` no `FreeSpace` do `~IGpuWorker`). A entrada passa de `Mapped` a `Reserved` na hora, e a tradução cai na Fase 1. A leitura de VA reservado não segue ponteiro de dispositivo (ramo `func_reserved` de `MemoryOperation`). Hipótese: lista ou imagem errada no fechamento, não `0xC0000005`. Fechar pede decidir no desenho se `MapSparse` sobre `Mapped` também fica retido.
- **Conferência 2, verificado por leitura:** `Free` retido segura a faixa do `FlatAllocator` (`DeviceMemoryManagerAllocator::Free`); `UnregisterProcess` retido segura o ASID (`id_pool`). O `HeapMapper` mapeia em `DAddr` fixo (`heap_mapper.cpp:52`), e os alocadores de VA da GPU liberam na hora (`nvhost_as_gpu.cpp:392,440`; `nvmap.cpp:94`). Esses são o caso `Map` sobre `Unmap` retido: o dreno desmapeia o mapeamento novo depois da Fase 4. Na SMMU, o `Map` por cima deixa uma entrada reversa duplicada em `compressed_device_addr`, e o dreno tira uma. Sobra uma entrada velha até o `host1x_core.reset()` logo depois.
- **Conferência 2, resíduo (hipótese):** o `UnregisterProcess` retido mantém o `Memory*` do processo em `registered_processes`. Se a mesma desmontagem soltar a última referência do `KProcess` nas Fases 1–4 (`m_process->Close` no fim do `~IGpuWorker`), o ponteiro fica solto até o dreno, e `UpdatePagesCachedCount` da GPU o seguiria. O processo do jogo vive até `kernel.Shutdown()` (`kernel.cpp:146–148`), depois do dreno. Antes, o mesmo caso seguia um ponteiro nulo (`MarkRegionCaching` no laço, sem teste de nulo). Não visto em log.
- **Conferência 3, verificado por leitura:** o dreno roda na thread de controle depois do `DrainWorker`. `MemoryManager::UnmapNow` → `RasterizerVulkan::UnmapMemory`: `CatchUpRender` volta na hora fora do emprestador (`vk_rasterizer.cpp:1488–1500`); depois vêm as travas dos caches e `ShaderCache::OnCacheInvalidation` (`shader_cache.cpp:138–142`). `DeviceMemoryManager::UnmapNow` → `InvalidateRegion` (`vk_rasterizer.cpp:3826`). Nenhum precisa de thread da GPU viva; é o estado de 10.13.
- **Conferência 4, verificado por leitura:** `Defer` só toma a trava da própria fila e nada embaixo dela; o contador é atômico. Os chamadores seguram a trava do handle e `unmap_queue_lock` (`nvmap.cpp:280,291`), `session_guard` (`container.cpp:118`), `m_guard` (`heap_mapper.cpp:62`) ou a trava de `nvhost_as_gpu` (`:409`); nenhuma é tomada sob a trava da fila. No dreno, a lista de donos vem antes da fila (só a troca). Os corpos não tomam a lista; só o construtor e o destrutor de `MemoryManager` a tomam.
- **Não reproduzido nem medido:** nada roda o fechamento na nuvem.

### 10.22 Parecer das correções de E1 Parte A sobre `0c57bf6f` (revisor, 2026-11-26)

A correção da perda de notificações está aprovada. A espera que deveria continuar ativa recebeu seu aviso nas duas versões da sonda.

A correção da memória gráfica ainda está incompleta. A entrega adiou as liberações mais comuns até a GPU terminar. Restam dois casos:

- Uma liberação que já estava em andamento quando o fechamento começou ainda pode concluir cedo. A sonda confirmou que abrir a proteção não espera nem retém essa operação.
- Liberar uma região esparsa ainda pode deixar uma parte dela sem memória antes da hora. Se a GPU ler essa parte, poderá receber zeros em vez dos dados do jogo. Também é possível reaproveitar um endereço enquanto sua liberação anterior está pendente e trocar a memória que o trabalho já aceito deveria ler.

Para fechar, o trabalho já aceito precisa continuar acessando a memória que lhe foi atribuída até a GPU terminar, inclusive quando a liberação começou antes do fechamento ou quando o endereço pode ser reutilizado. A verificação em jogo segue pelos logs das partidas normais.

### 10.23 Adendo de desenho fechado: `E1-A-B2` (fecha `10.22`) — `MapSparse`, bloqueio de reuso de faixas e barreira de desmapeamento em andamento (2026-11-26; sobre `226a9cf`)

Fecha os dois resíduos apontados em `10.22` sobre a base de `10.19` (`deferred_unmaps.h`), mantendo custo fora do fechamento fora do caminho quente:

1. **Esparsa (`Tegra::MemoryManager::MapSparse` na mesma FIFO de `Unmap`):**
   - `Tegra::MemoryManager::deferred_unmaps` (`src/video_core/memory_manager.h`, `.cpp`) passa a carregar `{Kind::Unmap | Kind::MapSparse, gpu_addr, size, is_big_pages}`.
   - `MemoryManager::MapSparse` entra pelo mesmo portão de `Unmap` (`DeferOrEnter`, item 3 abaixo): com a janela aberta, enfileira `Kind::MapSparse` e retorna mantendo as entradas `Mapped` intactas. Cobre em um único ponto os quatro sítios de liberação esparsa (`nvhost_as_gpu.cpp:398, 578, 620, 741`). No dreno pós-Fase 4, executa `UnmapNow` ou `MapSparseNow` na ordem FIFO exata.
2. **Bloqueio de reaproveitamento de endereços durante Fases 1–4:**
   - **Alocadores de VA do `nvhost_as_gpu` (`nvhost_as_gpu.cpp:392, 440, 735`):** cada `nvhost_as_gpu` possui um `DeferredUnmapQueue<VaFreeRequest>` (`{is_big_page, page_offset, page_count}`) registrado em `DeferredUnmapOwners`. Com a janela aberta, `allocator.Free(...)` fica retido (o endereço não volta ao `FlatAllocator` e nenhum `Map` seguinte pode reocupar a faixa); dreno pós-Fase 4 devolve todas as faixas antes de `CloseServices()`.
   - **Alocador de pin GMMU (`nvmap.cpp:94`, `host1x.Allocator().Free`):** retido na fila de `Host1x` enquanto a janela estiver aberta; dreno pós-Fase 4 (logo após `gmmu_manager`) libera as faixas retidas.
   - **Endereços fixos do `HeapMapper` (`src/core/hle/service/nvdrv/core/heap_mapper.cpp:63–72`):** `HeapMapper::Unmap` entra pelo mesmo portão; com a janela aberta, enfileira `{start, size}` **sem subtrair de `m_mapped_ranges` nem chamar `smmu.Unmap`**. Como a faixa segue em `m_mapped_ranges`, um `HeapMapper::Map` no mesmo `VAddr` (mesmo `DAddr` fixo) durante a Fase 1 vê a faixa já mapeada (`heap_mapper.cpp:45–48`) e não chama `smmu.Map` por cima (elimina sobrescrita e entrada reversa duplicada em `compressed_device_addr`). No dreno pós-Fase 4 (antes de `CloseServices`), `HeapMapper::DrainDeferredUnmaps` executa `UnmapNow` (subtrai de `m_mapped_ranges` e chama `smmu.Unmap`), e `~HeapMapper()` limpa o restante sem duplicar.
3. **Barreira de desmapeamentos em andamento + tolerância a ponteiro nulo no fechamento:**
   - **Contador de corpos em execução (`VideoCommon::SessionLifecycle`):** adiciona `std::atomic<u32> in_flight_unmaps{0}`, `in_flight_mutex` e `in_flight_cv`.
   - **Protocolo livre de corrida (`EnterImmediateUnmap` / `DeferOrEnter`):** toda entrada protegida (`DeviceMemoryManager::Unmap/Free/UnregisterProcess`, `Tegra::MemoryManager::Unmap/MapSparse`, `HeapMapper::Unmap` e os `Free` dos alocadores de VA) faz `in_flight_unmaps.fetch_add(1, seq_cst)` **antes** de ler `defer_unmaps.load(seq_cst)`. Se `false`, executa o corpo imediato sob RAII guard (`~Guard` faz `fetch_sub(1, acq_rel)` e só toma `in_flight_mutex` + `notify_all()` se o resultado for 0 **e** `defer_unmaps` estiver `true`); se `true`, decrementa imediatamente (acordando se 0) e chama `queue.Defer(req)`.
   - **`BeginUnmapDeferral()` (1º passo da Fase 1, antes de `BeginShutdown`/`CancelWaits`/`SuspendEmulation`/`StopServiceThreads`):** publica `defer_unmaps.store(true, seq_cst)` sob `in_flight_mutex` e espera `in_flight_cv` até `in_flight_unmaps.load(acquire) == 0`. Sem deadlock: nenhuma thread de GPU ou serviço foi parada ainda, e `BeginUnmapDeferral` não segura outra trava; aninhamento no mesmo thread (`HeapMapper::UnmapNow` → `DeviceMemoryManager::Unmap`) é seguro porque a chamada interna vê `defer_unmaps == true`, enfileira e retorna imediatamente. Ao sair de `BeginUnmapDeferral`, **zero** corpos de desmapeamento estão em execução e nenhum novo começa até `EndUnmapDeferral()`.
   - **Segunda proteção (resíduo que terminou 1 µs antes de `BeginUnmapDeferral`):** em `Tegra::MemoryManager::ReadBlockImpl` (`src/video_core/memory_manager.cpp:522–523, 534–535`) e `WriteBlockImpl` (`:565–566, 577–578`), no ramo `if (physical == nullptr) [[unlikely]]` (custo zero no caminho não nulo): quando `SessionLifecycle::Current().IsDeferringUnmaps()` estiver `true`, conta `SessionDiscard::NullAccesses` (impresso no resumo `[SessionLifecycle]`), preenche `dest_buffer` com zeros em `ReadBlockImpl` (ou avança `src_buffer` em `WriteBlockImpl`) e retorna em vez de fazer `memcpy` em `nullptr`. (Leituras por `TryRead`/`Read` já tratam `GetPointer == nullptr`.)
4. **Ordem de dreno pós-Fase 4 (após `DrainWorker`, antes de `CloseServices`):** `lifecycle.EndUnmapDeferral()` → dreno de `Tegra::MemoryManager` (`Unmap`/`MapSparse`) → dreno dos alocadores de VA (`nvhost_as_gpu`, `host1x.Allocator()`) e `HeapMapper` → dreno de `DeviceMemoryManager` (`Unmap`/`Free`/`UnregisterProcess`).
5. **Verificação (nuvem + `msvc-check`):**
   - Novos casos em `src/tests/video_core/session_lifecycle.cpp` (`-O2`, TSan, ASan+UBSan + mutantes em `session-lifecycle-mutants.py`): (a) `MapSparse` retido na janela mantendo entrada `Mapped` até o dreno; (b) `Free` de alocador de VA e `HeapMapper::Unmap` retidos impedindo reaproveitamento de faixa e sobrescrita por `Map` até o dreno; (c) corpo de desmapeamento já em andamento (preso em barreira) faz `BeginUnmapDeferral()` esperar até terminar antes de avançar a Fase 1, e uma chamada nova depois da flag vai direto para a fila (TSan); (d) leitura/escrita com ponteiro nulo na janela de fechamento retorna zeros/pula e incrementa `NullAccesses` sem crashar.
   - `sh tools/msvc-check/run.sh <base>` com 0 achados nos arquivos tocados.


### 10.24 Relato: o teto da sonda `diag_ceiling=early-no-flush` (E4) e as linhas de E1 em partidas normais (testador, 2026-11-26; build `226a9cf7`, `Release`; logs `36d63f0`, num zip: `2026-11-26/vibeden-logs-20261126-141942.zip`)

Na sessão seguinte à de 9.4, como pedia o `handoff-tester.md`. Ocarina embaixo da sacada, dois pares alternados, e o FE
na praça, um par; `medio` no padrão contra `medio EDEN_POLICY=diag_ceiling=early-no-flush`, pela rota (40 s parado;
no FE, o título esperado pelo print, 9.4). Janela de 30 s, de 5 a 35 s depois do `wait_stable`; linhas, média da janela.
Imagem a olho no print da cena: igual nos dois braços dos dois jogos.

| Partida | Log | Quadro | `1% low` | `>40 ms/min` | Draws/quadro | `flushes skipped` | GPU do host por leitura |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Ocarina, padrão (1) | `140111` | 29,9 ms | 25,9 | 4 | 25 | 0/s | 714 us |
| Ocarina, `early-no-flush` (1) | `140256` | 30,2 ms | 23,9 | 12 | 23 | 1.810/s | 2.390 us |
| Ocarina, padrão (2) | `140440` | 30,1 ms | 19,0 | 6 | 20 | 0/s | 963 us |
| Ocarina, `early-no-flush` (2) | `140624` | 29,9 ms | 25,8 | 2 | 22 | 1.860/s | 2.430 us |
| FE, padrão | `140806` | 36,8 ms | 22,5 | 368 | 10 | 0/s | 2.700 us |
| FE, `early-no-flush` | `140940` | 36,4 ms | 22,4 | 322 | 12 | 1.770/s | 2.510 us |

- **Médias no Ocarina:** padrão 30,0 ms (29,9 e 30,1), sonda 30,0 ms (30,2 e 29,9); ruído de 0,2 a 0,3 ms dentro de cada
  braço. O FE, uma partida por braço: 36,8 contra 36,4 ms.
- **`Read back wait` no Ocarina:** fila até a operação 1,30 e 1,41 ms no padrão, 1,41 e 1,26 ms com a sonda; leituras que
  esperaram 121 e 123/s contra 115 e 127/s. **`Read back early`:** cópias adiantadas 2.170/s nos quatro, 135 a 159 MiB/s.
  `[DiagCeiling]` aparece uma vez em cada log da sonda (`Warning`, na criação do rasterizador).
- **`Threads:` no Ocarina** (trabalho, giro): trás 79,6 e 79,4% (+9,3 e 8,6) no padrão, 78,9 e 78,5% (+9,0 e 9,1) com a
  sonda; worker 45,3 e 45,4% contra 40,6 e 41,2%; jogo 89,6 e 88,9% contra 87,5 e 87,0%.
- **Contador do D1 (`landings over held CPU writes`), outra vez diferente de 0** em todas: 49 a 110 por relatório no
  Ocarina, 60 e 70 no FE.
- **E1 nas seis partidas (`windows-pending.md`):** `[SessionLifecycle] ... violations=0` nas seis; a linha `[Policy]` com
  25 políticas; uma `audio renderer manager stopped` por partida e nenhuma `audio render system refused`;
  `deferred_unmaps=0 dropped_unmaps=0` no Ocarina e `deferred_unmaps=8400 dropped_unmaps=0` no FE. Fases do
  fechamento (`phase_ms`): Ocarina 30,9 a 34,8 / 0,8 / 3,6 a 3,9 / 0,3 a 0,8 ms; FE 45,3 e 48,6 / 0,9 / 3,5 e 3,6 /
  30,6 e 31,1 ms. As seis fecharam sem travar.
- **Fora do estudo: a suíte `tests.exe` do `windows-pending.md` não compilou** (`vibeden.ps1 tests`, `build-tests`,
  `226a9cf7`): `src/tests/core/hardware_audio_codec.cpp` (via `audio_core/opus/hardware_opus.h:11`) e
  `src/tests/core/batch_decoder.cpp:15` dão `C1083` sem `opus.h`; o alvo `tests` não recebe o include do Opus. O ninja
  parou ali (1.249 passos, o resto não chegou a rodar), nenhuma tag foi executada.

### 10.25 Relato: resíduos de E1-A-B2 por 10.23 (codador, 2026-11-26; sobre `4452e73d`)

```text
Item: E1 Parte A, E1-A-B2 pelo adendo 10.23 (fecha 10.22). Commits: `4452e73d..` (7 commits; o último é este relato). Relato: `critical-path-study.md` 10.25.
Harnesses: frame-stats-harness: 540 casos / 1344437 asserções nos três builds (-O2, TSan, ASan+UBSan; 6 casos novos `[session-lifecycle]`, 27 na tag); command-list-harness (inclui o `memory_manager.h` real): saída 0, com o fmt 12 da pasta do `msvc-check`; policy-harness: 105 casos / 1690 asserções (seis builds) e as seleções de 1 caso; `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `session-lifecycle-mutants.py` 85 de 85 derrubadas por asserção (11 novas, 3 reescritas, abaixo); controle 0 de 27; controles do executor 11 de 11; `service-stop-mutants.py` 16 de 16 (não tocado).
msvc-check: 14 arquivos, 12 verificados, 0 parciais, 1 não verificado (`device_memory_manager.inc`; o incluidor `gpu_device_memory_manager.cpp` com `--all-lines`: 0 achados), 1 falha (`nvhost_as_gpu.cpp`, abaixo), 0 achados.
Não compilou na nuvem: `core.cpp`, `memory_manager.cpp`, `heap_mapper.cpp`, `nvmap.cpp`, `host1x.cpp` (só `msvc-check`); `nvhost_as_gpu.cpp` (só `g++ -fsyntax-only`); `storage-cache-harness` já não compila na base (os erros de 10.21; nenhum novo sobre `MapSparseNow`/`DeferredUnmap`); memory-tracker-harness não rodou (não inclui header tocado).
Só o Windows confirma: fechar sem travar nem `0xC0000005`; `null_accesses=` na linha `[SessionLifecycle]` (esperado 0); havendo adiados, `unmaps held since phase 1 ran after phase 4: gpu_va= va_frees= heap= device=`.
Custo esperado: por draw, um teste de ponteiro nulo a mais por trecho de página nos quatro ramos mapeados de `ReadBlockImpl`/`WriteBlockImpl` (abaixo), não medido; nas entradas de desmapeamento (não são por draw: ioctl, timer, fim de sessão), dois RMW sequencialmente consistentes e uma carga, contra uma carga antes.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Desvio (custo no caminho quente):** 10.23 item 3 supõe o ramo `if (physical == nullptr) [[unlikely]]` em `memory_manager.cpp:522–523, 534–535, 565–566, 577–578`; na base ele não existe (o `memcpy` segue direto o `GetPointer`). Entrou o teste, com a mudança toda dentro dele; fora da janela o ramo cai no `memcpy` de antes (o caminho do crash fica igual). O `GetPointer` já desvia em `phys_addr == 0`; se o compilador funde os dois não foi conferido.
- **Lacuna decidida (barreira):** espera por `std::atomic::wait`/`notify_all` no próprio contador, não `mutex` + `condition_variable`: a `condition_variable` não tem construtor `constexpr` e o ciclo de vida é global `constinit`. O protocolo é o de 10.23 (`fetch_add` antes de ler a janela, tudo `seq_cst`); `EnterUnmapBody` devolve o guarda RAII (`UnmapBody`). `Defer` saiu: `DeferOrEnter` é a única entrada e, se a janela fechou entre a leitura e a trava da fila, tenta entrar de novo.
- **Lacuna decidida (guarda do nulo):** `AbsorbNullRead`/`AbsorbNullWrite` no `SessionLifecycle`, testáveis e mutáveis no harness; `memory_manager.cpp` só os chama no ramo nulo.
- **Lacuna decidida (donos):** `nvhost_as_gpu` e `HeapMapper` entram numa lista de donos (como `Tegra::MemoryManager` em 10.21); o dreno de cada `nvhost_as_gpu` roda sob o `mutex` dele. A fila de pin é membro do `Host1x` (único). O `~HeapMapper` descarta os pedidos retidos sem contar em `dropped_unmaps`: a varredura de `m_mapped_ranges` do destrutor desmapeia cada faixa uma vez. Um `nvhost_as_gpu` destruído antes do dreno leva os pedidos com os alocadores, contado em `dropped_unmaps`.
- **Consequência do portão único em `MapSparse`:** o `MapSparse` de `AllocateSpace` (`nvhost_as_gpu.cpp:383`, reserva, não liberação) também fica retido; um `Map` fixo na mesma faixa na Fase 1 é sobrescrito por `Reserved` no dreno, sem thread da GPU.
- **Conferência 1, deadlock da espera (verificado por leitura):** um corpo pode esperar só por travas: `command_map_mutex` (`memory_manager.cpp:309,333`), `texture_cache.mutex`/`buffer_cache.mutex` (`vk_rasterizer.cpp:3833,3840,4204,4209,4219`), `mapping_guard`, a trava do `FlatAllocator`, `m_guard` (`heap_mapper.cpp:87`); o `CatchUpRender` volta na hora fora do emprestador e da frente (`vk_rasterizer.cpp:1488–1500`), e os chamadores são threads de serviço e o timer. Nenhum espera `CancelWaits`, `request_stop`, `SuspendEmulation`/`suspend_guard`, `StopServiceThreads` ou a GPU parar: na entrada da Fase 1 tudo isso ainda roda, e quem chama `ShutdownMainProcess` não segura trava (`emu_thread.cpp:78`, `yuzu.cpp:392`). `BeginUnmapDeferral` é o primeiro passo (`core.cpp:525`).
- **Conferência 2, aninhamento (verificado por leitura):** `HeapMapper::UnmapLocked` → `DeviceMemoryManager::Unmap` e `NvMap::UnmapHandle` (`nvmap.cpp:83–113`: GMMU, pin, SMMU ou heap) caem em filas diferentes; o dreno (`core.cpp:608–613`) vai GMMU → alocadores de VA e pin → heap → SMMU, a ordem causal de cada cadeia. Única inversão: em `FreeMappingLocked`/`UnmapBuffer` o `Free` do VA vem antes do `MapSparse`/`Unmap` do GMMU; no dreno nenhum `Map` corre entre os dois. Cada pedido está numa fila só e o `Drain` troca o vetor: roda uma vez; a chamada aninhada no dreno roda na hora (janela fechada). Resíduo: um corpo de `HeapMapper` que entrou antes da flag tem o `Unmap` aninhado da SMMU retido; um `Map` no mesmo `VAddr` então mapeia o mesmo `DAddr` por cima (o caso de 10.21), só nessa corrida.
- **Conferência 3, sítios (verificado por grep em `src/core` e `src/video_core`):** `gmmu->Unmap` `nvhost_as_gpu.cpp:435,461,777`, `gmmu->MapSparse` `:383,433,613,655,775` e `host1x.gmmu_manager.Unmap` `nvmap.cpp:92` passam por `MemoryManager::Unmap/MapSparse`; `allocator.Free` `nvhost_as_gpu.cpp:427,474,769` por `FreeVaLocked`; `host1x.Allocator().Free` por `FreePinRange` (`nvmap.cpp:95`); SMMU `nvmap.cpp:104–105`, `container.cpp:129,133`, `heap_mapper.cpp` (destrutor e `UnmapLocked`) pelas entradas da SMMU; `mapper->Unmap` `nvmap.cpp:111` pelo `HeapMapper`. Fora: `main_allocator.Free` (`device_memory_manager.inc:169`) é o corpo de `FreeNow`; `virtual_ranges.Unmap` (`buffer_cache.h:188`) é contabilidade do cache chamada pelos corpos; os desmapeamentos do kernel são da memória do convidado, não da tradução da GPU.
- **Conferência 4, guarda do nulo (verificado por leitura):** `AbsorbNullRead/Write` (`session_lifecycle.h:370,380`) devolvem falso com a janela fechada, e os quatro sítios (`memory_manager.cpp:547,566,602,620`) seguem para o `memcpy` como antes.
- **Testes:** reais o `SessionLifecycle`, a fila e a lista de donos; modelos da SMMU, do VA da GPU, do alocador de VA (`nvhost_as_gpu`/`Host1x`), do `HeapMapper` e dos ramos mapeados de `ReadBlockImpl`/`WriteBlockImpl` (as classes reais pedem o kernel e o rasterizador). (a), (b) VA e (b) heap falham sem o portão no modelo (mutação temporária, desfeita: 7, 10 e 10 asserções); (c) e (d) pelos mutantes novos: `begin-no-wait`, `enter-not-counted`, `held-entry-stays-counted`, `leave-no-decrement`, `leave-no-notify`, `null-read-outside-window`, `null-write-outside-window`, `null-read-not-zeroed`, `null-read-uncounted`, `summary-null-missing`, `discard-noop`; `defer-never`, `defer-uncounted` e `defer-held-but-run` reescritos para `DeferOrEnter`. Sem mutante: ler a janela antes do `fetch_add` (só uma corrida a derruba). Surpresa: `owners-remove-noop` abortava o caso do heap (double free no dreno) em vez de falhar asserção; corrigido no commit próprio do teste.
- **msvc-check, `nvhost_as_gpu.cpp`:** o clang 18 cai ("Stack dump") ao instanciar `WrapVariable` de `NativeRemap` (`ioctl_serialization.h:126`), também na base `4452e73d` (verificado com o arquivo da base); `g++ -fsyntax-only` com as mesmas inclusões: sem erro nem aviso.
- **Não reproduzido nem medido:** nada roda o fechamento na nuvem.

### 10.26 Parecer do delta de E1-A-B2 sobre `1cdc8f1d` (revisor, 2026-11-26)

O E1 ainda fica aberto. O delta passou a esperar liberações já em andamento e a adiar a liberação de regiões esparsas. Ainda dá para pedir de novo um endereço fixo que está reservado para a GPU. A revisão confirmou que essa nova reserva é aceita e que a liberação anterior pode apagá-la. Se o endereço passar a apontar para outra memória antes de a GPU terminar, o trabalho pendente pode usar os dados errados.

Para fechar, toda mudança que reaproveite uma faixa ainda em uso precisa aguardar o fim do trabalho que depende dela. A confirmação deve cobrir tanto uma nova reserva no mesmo endereço quanto a troca da memória por trás de um endereço que já estava reservado.

A sonda confirmou o comportamento do alocador e da fila de liberações. O efeito em jogo segue pendente. O custo da proteção adicional nas leituras e escritas também ainda não foi medido.

### 10.27 Relato: diag_skip pula antes de emprestar o draw (codador, 2026-11-26; sobre `0d1c192d`)

O rótulo 10.26 já era do parecer do revisor; este usa o seguinte. Com `render_thread=on` (o padrão), `diag_skip=draws|draws-dispatches` não media o back sem desenhar: `Draw` chamava `TryPostDraw`, que recusa todo draw com `facts.diagnostic`, e então emprestava o draw (`LendDraw`, síncrono E para R); só `DrawDirect` pulava, na R. A sonda medeu um empréstimo por draw. **O teto de E2 em 9.4 (29,2 ms, `diag_skip=draws`) está retirado por esse artefato e precisa ser medido de novo** (a linha `Back thread` deve mostrar `prepare draw` 0 e a R perto de ociosa, sem o giro +63%).

- Correção: `SkipsDrawAtEntry(diag_skip)` (`diag_skip.h`) testado no topo de `Draw` e de `DrawIndirect`, antes do post e do empréstimo. `DrawCarried` só é chamado por `Draw`, então fica coberto pelo teste dele (os testes internos de `DrawDirect` e `DrawCarriedDirect` ficam). Com `diag_skip=off` é um desvio `[[unlikely]]` num membro lido no construtor.
- `DispatchCompute` não é emprestado nem postado: roda na E, depois de `CatchUpRender`, que sem draws postados não espera. Sem problema.
- Entrada de malha: não é entrada própria, é o lançamento dentro de `PrepareDraw`; `draw-calls` o pula como a chamada do draw.
- `draw-calls` prepara todo draw e segue o caminho normal (posta ou empresta como no padrão): `facts.diagnostic` recusa o post, então cada draw é emprestado. É o mesmo custo de empréstimo, mas aí ele faz parte do que o modo mede (preparar sem gravar); ler com isso em mente.
- `DrawTexture` não é pulado por nenhum modo (nem antes, nem agora), e é emprestado.
- Só um jogo mostra o efeito: o teste puro cobre a decisão, não a ordem das chamadas no rasterizador.

### 10.28 Relato: o teto do E2 medido de novo, com o `diag_skip` de 10.27, e a suíte `tests.exe` (testador, 2026-11-26; build `6a8528a2`, `Release`; logs `4d0860f`, num zip: `2026-11-26/vibeden-logs-20261126-164202.zip`)

Ocarina embaixo da sacada, `medio`, pela rota (40 s parado); os braços com a sonda usaram uma cópia da rota com o piso
do `wait_stable` em 18 ms (a cena com a sonda roda a ~21 ms, fora da faixa de 25 a 50 ms; na primeira, `160101`, a rota
parou ali e a janela foi tomada à mão, 40 s parado antes do `quit`). Janela de 30 s, do `quit` menos 36 ao `quit`
menos 6. Imagem preta de propósito nos braços da sonda. Todas fecharam sem travar.

| Partida | Log | Quadro | `1% low` | `>40 ms/min` | Draws/quadro |
| --- | --- | --- | --- | --- | --- |
| padrão (1) | `155622` | 29,9 ms | 21,1 | 2 | 19 |
| `diag_skip=draws` (1) | `160101` | 21,6 ms | 36,4 | 0 | 1.972 |
| `diag_skip=draws` (2) | `163446` | 21,6 ms | 34,7 | 0 | 1.977 |
| padrão (2) | `164020` | 30,6 ms | 20,4 | 4 | 19 |
| padrão (3) | `163630` | 30,3 ms | 27,0 | 0 | 23 |
| `diag_skip=draws-dispatches` | `163812` | 18,6 ms | 35,5 | 2 | 1.945 |

| Partida | `Back thread` (ocupada; `prepare draw`; `other busy`) | `Threads:` front / back / render / worker / game (giro) |
| --- | --- | --- |
| padrão (1) | 90,4%; 0,9%; 76,4% | 47,9 (+16,8) / 81,0 (+8,1) / 35,3 (+38,9) / 45,4 / 89,1 |
| `draws` (1) | 75,3%; 0,0%; 53,6% | 72,0 (+18,4) / 69,1 (+18,3) / 9,3 (+36,0) / 22,5 / 92,4 |
| `draws` (2) | 74,3%; 0,0%; 53,1% | 71,5 (+18,3) / 68,0 (+18,3) / 9,5 (+35,1) / 22,1 / 91,1 |
| padrão (2) | 91,6%; 0,9%; 76,1% | 46,5 (+16,5) / 80,4 (+8,5) / 37,5 (+37,3) / 45,8 / 89,7 |
| padrão (3) | 91,3%; 1,1%; 75,3% | 46,5 (+16,6) / 79,8 (+9,0) / 36,5 (+37,5) / 46,2 / 89,3 |
| `draws-dispatches` | 70,6%; 0,0%; 61,0% | 82,3 (+9,9) / 66,5 (+22,3) / 10,7 (+41,0) / 11,5 / 94,8 |

- **Médias:** padrão 30,3 ms (29,9, 30,6 e 30,3), `draws` 21,6 ms nas duas, `draws-dispatches` 18,6 ms (uma).
- **A conferência do handoff:** `prepare draw` 0,0% nos três braços da sonda; o trabalho da render cai de 35 a 37,5% para
  9,3 a 10,7%, mas o giro dela fica em +35 a +41%, como no padrão (+37 a +39%). Pelo critério de `566aff5d` (o trabalho,
  não o giro) passa; o agente parou depois da primeira partida pelo critério antigo e seguiu com o aval do usuário.
- **Uma partida perdida:** a primeira tentativa do padrão (2) (`163243`) fechou sozinha aos 8,6 s do boot, com o
  `[Health]` e a gravação da configuração (fechamento normal, sem `quit` do servidor nem crash); refeita (`164020`).
- **Suíte `tests.exe` (`vibeden.ps1 tests` com as 13 tags de `windows-pending.md`): ainda não compila.** Três tentativas
  na sessão, cada uma parando num arquivo: em `6a8528a2`, `opus.h` (corrigido em `1cdc8f1d`); em `a88e24d0`,
  `ring_shortcuts.cpp(39)` `C4388` e `native_shader.cpp` `C1128` (`/bigobj`), corrigidos em `c7b0df61`; **em `566aff5d`,
  o primeiro e único erro: `src/tests/video_core/render_view.cpp(2835): error C4388` ("==" com e sem sinal).** Nenhuma
  tag rodou.
  **Em `d5195159` (com `a28113f7`) compila tudo e para no link:** `native_interpolation.cpp.obj : error LNK2019`
  `Shader::Backend::GLSL::EmitContext::EmitContext` (e `GLSL::EmitGetAttribute`), em `CATCH2_INTERNAL_TEST_6`; o teste
  usa o backend GLSL, e o `vibeden.ps1` configura com `ENABLE_OPENGL=OFF` (hipótese: o GLSL não entra no link). Nenhuma
  tag rodou.

### 10.29 Desenho curto de E2: equilibrar `GPUBack` e `GPURender` em quatro degraus (Neon, 2026-11-26; sobre `a28113f`)

Classe: **desempenho — experimento por degraus atrás de política, desligado por padrão** (`AGENTS.md` 4.1). Baseado nos
perfis e ETL de **Ocarina e FE** (`9.5`, `a8e735fa`) e no teto corrigido de `10.28` (`30,3 → 21,6 ms`, `−8,7 ms`).

**Por quê (o mesmo gargalo estrutural nos dois jogos):** `GPUBack` satura em `852 ms/s` (Ocarina) e `776 ms/s` (FE),
enquanto `GPURender` fica ~67% ociosa (`305` e `260 ms/s` de trabalho útil). Dentro da `GPUBack`, `TryPostDraw` +
paradas por `GPURender` somam **`452 ms/s` no Ocarina e `416 ms/s` no FE** (>50% da thread gargalo!). Cada degrau entra
atrás de política (`e2_draw_path=off|e2-1|e2-2|e2-3`, padrão `off`, caminho antigo intacto quando `off`, modo no log e
contadores), mede-se no Ocarina e no FE, e só se promove com ganho real e imagem certa (`AGENTS.md` 4.1).

#### 10.29.1 Degrau `E2-1` — Cortar o imposto puro da ponte `E → R` e reduzir de 3 para 1 tomada de `buffer_cache.mutex` por draw
- **Alvo medido nos dois jogos (`9.5`):** `111,0 ms/s` no Ocarina (`Fill` `45,9`, `CaptureHandles` `45,8`, `TryPostDraw` self `19,3`) e `83,1 ms/s` no FE (`Fill` `44,8`, `CaptureHandles` `20,5`, `TryPostDraw` self `17,8`), além de 2 tomadas extras de `buffer_cache.mutex` por draw.
- **Mudanças localizadas:**
  1. **Trava única de `buffer_cache.mutex` em `TryPostDraw` (`vk_rasterizer.cpp:1892, 1976, 2030`):**
     - `GraphicsPipeline::CaptureHandles` (`vk_graphics_pipeline.cpp:548–561`) aceita `caller_holds_buffer_mutex=true`, consultando `buffer_cache.IsRegionGpuModified` direto sem re-travar o mutex a cada tabela/registro; a tomada única abre antes de `CaptureHandles` (após checagens sem trava e `DescriptorRoom`/`samples_budget`) e cobre `CaptureHandles` + `pipeline->Configure(is_indexed)` (`EHalf`) + a checagem `!HasStorageScatter()` → `FlushStorageWrites()` (quando `!scatter`, `FlushStorageWrites()` só limpa o batch sem gravar no scheduler, `vk_rasterizer.cpp:2034`). Só no caso raro `scatter == true` solta o lock, chama `CatchUpRender(StorageScatter)` e dá flush.
  2. **Eliminar a varredura de 4,3 KB de `RenderViewState::FillStages` (`vk_rasterizer.cpp:260–289`) e cópia integral de `draw_state` (`:306`):**
     - `Maxwell3D` passa a manter `std::array<u32, Maxwell::MaxShaderStage> cbuf_dirty_mask{}` (20 bytes), marcando o bit `(1u << index)` nos funis de bind de cbuf (`ProcessCBBind`, bind de canal, reset e `NoteHleMacroFields`). `FillStages` itera só os bits setados (`std::countr_zero`) e zera a máscara — 0 iterações quando nada mudou, sem comparar `90 × 24 B` por draw.
     - Em `TryPostDraw`, `Fill` pula a cópia de `update.draw_state = bound.draw_manager.draw_state` (`:306`) para draws postados (em `PlayDraw`, `slot.params` e `slot.mesh_groups` já carregam o draw; `LendDraw` continua sincronizando completo em `SyncViewEngine`).
  3. **Acelerar `CaptureHandles` (`vk_graphics_pipeline.cpp:536–734`):**
     - Cache de ponteiro de página de 4 KiB (`handle_page` / `handle_page_pointer`, no molde de `ConfigureSplitImpl:1924–1946`) no lugar de `memory.Read<u32>` por palavra.
     - Memo por `(base, size, CommandMapGeneration, buffer_cache.binding_epoch)` para tabelas de textura em buffer (`:694–733`): quando a tabela limpa não mudou desde a captura anterior (e nenhuma escrita de stream tocou a faixa), reutiliza o bloco imutável já capturado em vez de repetir `ReadBlockUnsafe(base, dst, span)` por draw.
- **Previsto (hipótese):** `GPUBack` −50 a −75 ms/s nos dois jogos (~1,5–2,5 ms/quadro no Ocarina e no FE), sem tocar em `TextureCache` nem no formato de `PlayDraw`. **O que derruba:** `GPUBack` cair < 25 ms/s nos dois jogos, erro de imagem, ou `e_wait_holding_lock > 0`.

#### 10.29.2 Degrau `E2-2` — Derrubar `CatchUpRender` e `LendDraw` (`82,6 ms/s` Ocarina, `109,3 ms/s` FE)
- **Alvo medido nos dois jogos (`9.5`):** `GPUBack` perde `82,6 ms/s` no Ocarina (`62,2` giro `Park` + `20,4` sono ETL; 73% `CatchUpRender`, 23% `LendDraw`) e `109,3 ms/s` no FE (`76,3` giro + `33,0` sono; **`40,2 ms/s` só em `Draw → LendDraw → CatchUpRender`**).
- **Pré-requisito de medida (zero chute, `AGENTS.md` 5.4):** ler na linha `Render thread` de uma `medio` (Ocarina e FE) o ranking exato dos `LendReason` e `CatchUpSite` que disparam hoje, e atacar os 2–3 primeiros.
- **Alvos já verificados no código:**
  1. **Postar `DrawCarried` e `DrawIndirect` (`vk_rasterizer.cpp:2754, 2820`):** hoje 100% emprestados (`LendReason::Indirect`). Passar `{VkBuffer indirect_buf, u64 offset, u32 draw_count, u32 stride, bool is_indexed}` no pacote `E → R` elimina o empréstimo síncrono (retendo o `VkBuffer` até `R` passar do pacote, contrato de `10.29.3`).
  2. **Eliminar `CatchUpSite::DescriptorRoom` (`vk_rasterizer.cpp:1926`):** morre automaticamente quando `guest_descriptor_queue` passa a ter dono único em `GPURender` (`E2-3`), ou ampliando o anel de slots (64 → 128) se `slot_wait` aparecer no FE (`8,9 ms/s` em `9.5`).
  3. **Postar o top `CatchUpSite` fora de draw** que aparecer no ranking da `medio` (ex.: `BlitCopy` / `SignalFence` / `DispatchCompute` sem retorno síncrono para `E`), mantendo o restante em `CatchUpRender`.
- **Previsto (hipótese):** `GPUBack` −45 a −70 ms/s (~1,5–2,5 ms/quadro, com destaque no FE). **O que derruba:** `Park` + sono em `GPURender` não cair ≥ 30% ou quebra de sincronia/imagem.

#### 10.29.3 Degrau `E2-3` — Mover escrita de descritores de buffer e binds de geometria para `GPURender` (dona única de `guest_descriptor_queue`)
- **Alvo medido nos dois jogos (`9.5`):** `ConfigureSplitImpl` (`EHalf`) custa **`204,5 ms/s` no Ocarina** (`BindHostStageBuffers` `60,7`, `BindHostGraphicsUniformBuffer` `43,0`) e **`161,1 ms/s` no FE** (`BindHostStageBuffers` `31,5`, `UpdateGraphicsBuffers` `26,5`), enquanto `GPURender` tem **~670 ms/s livres**.
- **Linha de corte exata (zero `buffer_cache.mutex` em `GPURender`):**
  - **Fica na `GPUBack` (dentro da trava única de `E2-1`):** coerência, `UpdateGraphicsBuffers`, `TouchBuffer`, `memcpy` de uniformes rápidos / root tables para o stream buffer (ordem contra escritas da CPU do jogo), e emissão de um **registro plano imutável `BufferDrawRecord`** (em arena linear por slot, zero alocação de heap):
    - `index_binding` (`VkBuffer`, `offset`, `VkIndexType`, `valid`) + `vertex_bindings` (`first`, `count`, arrays inline de `VkBuffer`/`offset`/`size`/`stride` só para os bindings ativos);
    - `buffer_descriptors`: array compacto de `{u16 descriptor_index, VkBuffer handle, u32 offset, u32 size}` para UBOs e SSBOs na ordem de `descriptor_ranges`.
    - `BufferCommands` do pacote só recebe comandos reais de cópia/upload/barreira (`CopyBuffer`, `PostCopyBarrier`) quando `any_buffer_uploaded == true` (~5% dos draws), eliminando `DrawCommandsScope` + `Detach` + `ReplayDetached` para binds de geometria nos ~95% restantes.
  - **Vai para `GPURender` (sem `buffer_cache.mutex`):**
    - **Dona única de `guest_descriptor_queue`:** `Acquire(...)`, gravação dos descritores de buffer a partir de `BufferDrawRecord` + descritores de textura (já em `R`) + `EndDrawRanges` — elimina `SeekInDraw`, `RangeWriter` dividido entre threads, `continuation->draw_start` e `CatchUpSite::DescriptorRoom`.
    - Gravação direta no `scheduler` de `BindIndexBuffer`, `BindVertexBuffers(2EXT)`, `MakeDrawParams`, `ConfigureDraw`, `UpdateDynamicStates` e `Draw`/`DrawIndexed`/`DrawMeshTasksEXT`.
- **Contrato de vida de `VkBuffer` (obrigatório):** todo `VkBuffer` citado em `BufferDrawRecord` vive até `GPURender` aposentar o pacote (`render_thread->Played() >= retired_at`). Em `BufferCache::DeleteBuffer` (`src/video_core/buffer_cache/buffer_cache.h:4013–4020`, estendendo `RetainCommandBuffer`), quando `!render_thread->CaughtUp()`, o `Vulkan::Buffer` movido entra em `retired_for_render` carimbado com `render_thread->Posted()`; quando `Played()` ultrapassa o carimbo (varredura barata no `TickFrame` e no início de `UpdateGraphicsBuffers`), `E` empurra o buffer para o `delayed_destruction_ring` normal da GPU (que espera o tick Vulkan). Em shutdown (Fase 3 de E1, após `render_thread->Stop()`), `retired_for_render` esvazia no `delayed_destruction_ring` antes do `WaitIdle` da Fase 4.
- **Previsto (hipótese):** `GPUBack` −55 a −90 ms/s e `GPURender` +50 a +80 ms/s (equilibrando ambas em ~17–19 ms/quadro no Ocarina; **quadro do Ocarina ~22–24 ms** somando `E2-1..E2-3`, e **FE travado no teto de 30 FPS / 33,3 ms**). **O que derruba:** `GPURender` subir sem `GPUBack` cair pelo menos metade, UAF/validação Vulkan em `VkBuffer`, ou quadro total não cair ≥ 3 ms no Ocarina.

#### 10.29.4 Degrau `E2-4` (condicional, só se `E2-1..E2-3` ainda deixarem `GPUBack > 16 ms` no Ocarina)
- Memo de `PipelineCache::CurrentGraphicsPipeline()` por geração de shaders/estado fixo (`24,0 ms/s` Ocarina, `21,4 ms/s` FE) e compactação do anel `PostedSlot` em arena linear de bytes.

#### 10.29.5 O que NÃO muda, verificação e promoção (`AGENTS.md` 4.1 e 6)
- **Não muda:** semântica de coerência de `BufferCache`/`TextureCache`, `SessionLifecycle` (E1), `src/yuzu/`, nem o caminho `e2_draw_path=off` (intacto quando desligado).
- **Verificação na nuvem por degrau:**
  - `E2-1`: casos puros para `cbuf_dirty_mask` e memo de tabela limpa em `frame-stats-harness` + mutantes dedicados + `policy-harness` + `msvc-check` (0 achados).
  - `E2-2`/`E2-3`: casos puros em `frame-stats-harness` (`-O2`, TSan, ASan+UBSan) para `BufferDrawRecord` + fila `retired_for_render` (provando que nenhum buffer sai antes de `Played() >= stamp` e todos drenam em `Stop()`), com mutantes dedicados + `msvc-check` (0 achados).
- **Medição no Windows (cada degrau como experimento):** `medio` + print no Ocarina embaixo da sacada e no FE na praça (`off` vs degrau ativo na mesma sessão), checando: `GPUBack` cai, `GPURender` absorve sem saturar, `CatchUpRender`/`e_wait_holding_lock=0`, imagem certa; antes da promoção ao padrão, conferir Bananza e Pokopia (`perf-ledger.md`) e passar pelo revisor final.

### 10.30 Parecer do desenho de E2 e da sonda de draws sobre `cfeb9d54` (revisor, 2026-11-26)

**O E2 é a prioridade certa. O primeiro degrau precisa de dois ajustes antes do experimento.** O perfil dos dois jogos mostra que preparar draws ocupa boa parte da trás, enquanto a frente espera. A render tem margem para receber mais trabalho. Julgar a transferência pelo tempo de quadro e pelas quedas, incluindo qualquer espera que passe para os núcleos do jogo.

- **E2-1 · Estado da geometria.** Ao pular a cópia proposta, a render ainda precisa receber o tipo de primitiva de cada draw. Hoje ela usa esse estado para decidir como reiniciar uma sequência de primitivas e quando aplicar o deslocamento de profundidade. Uma sequência que alterna linhas e triângulos pode usar as regras da geometria anterior e mudar a imagem. Carregar esse estado no pacote e verificar uma sequência que alterna os tipos.
- **E2-1 · Reaproveitamento de dados de textura.** O jogo pode mudar os dados da tabela no mesmo endereço, sem trocar o mapeamento nem os buffers. A chave proposta permite reutilizar dados antigos nesse caso. Manter a leitura de cada draw até haver uma forma de reconhecer essas escritas, inclusive por outro endereço da mesma memória. A redução da varredura de estado e a consolidação das travas podem ser medidas separadamente desse reaproveitamento. Para as travas, medir também quanto tempo o núcleo do jogo fica esperando, sobretudo no FE.
- **E2-2 · Tirar primeiro as esperas mais caras.** Priorizar tempo total perdido por motivo, incluindo giro e sono, junto com a frequência. No FE já aparecem cerca de 40 ms/s de giro ao esperar antes do empréstimo de draws comuns. A proposta de postar draws indiretos precisa conservar as formas que leem a quantidade de draws de outro buffer e as que usam contagem em bytes. Casos sem pacote equivalente continuam no caminho atual. O aumento da fila só vale se as esperas e a cauda do quadro melhorarem.
- **E2-3 · Manter recursos até a GPU terminar.** A render terminar de gravar um draw ainda deixa trabalho que pode estar na fila de envio ou na GPU. A fila de descarte indicada vence após um número fixo de quadros e pode destruir um buffer que ainda esteja em uso. A sonda confirmou que a fila libera o recurso sem verificar a conclusão da GPU. A proteção precisa durar até o último uso real, inclusive sob atraso da GPU e durante o fechamento. O desenho deve também definir quem grava e recicla os descritores usados pelo compute e pelos draws que continuam no caminho síncrono.
- **Régua de desempenho.** No FE, cerca de 9 ms/s de espera já estão dentro dos 307 ms/s de preparação e entram de novo na parcela de espera. Os totais servem para localizar o gargalo, com a sobreposição retirada antes de somar ganhos. O Ocarina passou de 30,3 a 21,6 ms quando a sonda retirou draws inteiros. Esse resultado justifica a prioridade e inclui trabalho que E2 terá de preservar. Medir cada degrau contra o anterior com a mesma carga, a cauda do quadro, a espera dos núcleos e o custo por draw. Os 22–24 ms no Ocarina e os 30 FPS no FE seguem como hipóteses. Para o E5, os despertares identificam onde investigar as travas. Ainda falta atribuir a espera à trava que o desenho pretende remover.

**Sonda de draws (§10.27) aprovada para diagnóstico.** Ela pula os draws comuns e indiretos antes do empréstimo. Usar o resultado como referência da remoção de draws inteiros. A rodada removeu trabalho gráfico de propósito e não mede o ganho de reorganizá-lo.

**Verificação.** Conferidos os dois perfis de CPU e os extratos do ETL. A sonda de retenção usou a fila atual fora do Vulkan. O E2 ainda está em desenho, sem A/B da implementação. O último ponto do E1 segue pendente conforme a revisão anterior.

### 10.31 Adendo de fechamento de `10.30` para E2 (Neon, 2026-11-26; sobre `9af8682`)

Incorpora todos os pontos do parecer `10.30` antes do experimento `E2-1`:

1. **`E2-1` · Estado da geometria (`vk_rasterizer.cpp:162, 187, 306, 4956, 5415, 5529`, `vk_query_cache.cpp:1051`, `maxwell_3d.h:3081–3091`):**
   - Verificado por busca em `renderer_vulkan/`, `texture_cache/` e `query_cache/`: o único campo de `view.draw_manager.draw_state` lido em `GPURender` (`PlayDraw`) é **`draw_state.topology`** (`UpdateDynamicStates:4956`, `UpdatePrimitiveRestartEnable:5415`, `UpdateDepthBiasEnable:5529` e `vk_query_cache.cpp:1051`).
   - Em `ViewUpdate`, em vez de omitir o estado ou copiar `DrawManager::State` inteiro (que contém `std::vector<u8> inline_index_draw_indexes`), entra `bool draw_state_full{false}` + `Maxwell3D::Regs::PrimitiveTopology draw_topology{}` (4 bytes). Nos draws postados, `Fill` grava `draw_state_full = false` e `draw_topology = bound.draw_manager.draw_state.topology`; `ApplyViewUpdate` escreve `view.draw_manager.draw_state.topology = update.draw_topology`. Em `SyncViewEngine`/`LendDraw`, `draw_state_full = true` continua copiando o `draw_state` completo.
   - **Teste obrigatório em `frame-stats-harness`:** sequência de draws postados alternando topologias (`Lines` → `Triangles` → `Points` → `TriangleStrip`), verificando que `view.draw_manager.draw_state.topology` e as decisões derivadas (primitive restart e depth bias enable) atualizam a cada draw.

2. **`E2-1` · Sem reaproveitamento de tabela de textura + separação entre varredura de estado e trava única (`vk_graphics_pipeline.cpp:694–733`):**
   - **Memo de tabela limpa removido de `E2-1`:** o convidado pode sobrescrever uma tabela limpa no mesmo endereço (ou por alias de VA) sem mover `CommandMapGeneration` nem `buffer_cache.binding_epoch`. `CaptureHandles` continua lendo a memória viva a cada draw, acelerado só pelo cache de ponteiro de página de 4 KiB (`handle_page`/`handle_page_pointer`, sem estado velho).
   - **Modos separáveis na política:** `e2_draw_path=off|e2-1-state|e2-1|e2-2|e2-3` (padrão `off`). `e2-1-state` liga apenas `cbuf_dirty_mask` + `draw_topology` compacta + cache de página 4 KiB em `CaptureHandles`; `e2-1` soma a consolidação de `buffer_cache.mutex` (3 → 1 por draw). Na `medio` (especialmente no FE), comparar `Cache locks` e o tempo de espera dos núcleos do jogo (`OnCPUWrite`) entre `off`, `e2-1-state` e `e2-1`.

3. **`E2-2` · Priorizar tempo perdido (`giro + sono`) e preservar todas as formas de `DrawIndirect` (`vk_rasterizer.cpp:2839–2875`):**
   - Antes de codar `E2-2`, classificar `LendReason` e `CatchUpSite` por **tempo total perdido (giro + sono, `ms/s`) junto com a frequência** no Ocarina e no FE — investigando em especial os **`~40,2 ms/s`** gastos no FE em `Draw → LendDraw → CatchUpRender` (draws comuns recusados antes de postar).
   - Para `DrawIndirect`, preservar explicitamente as três formas: `is_byte_count` (`DrawIndirectByteCountEXT`), `include_count` (`DrawIndirectCount`/`DrawIndexedIndirectCount`, com retenção do `count_buffer`) e indireto simples. Qualquer forma sem pacote equivalente permanece em `LendDraw` (nunca degradada em silêncio).
   - Aumento da fila (`64 → 128`) só entra se reduzir `slot_wait` e melhorar a cauda do quadro (`1% low` / `>40 ms/min`).

4. **`E2-3` · Vida real de `VkBuffer` até a conclusão da GPU e dono serializado de `guest_descriptor_queue`:**
   - **Sem `DelayedDestructionRing` (`delayed_destruction_ring.h:17–32`):** a fila atual limpa após 8 `TickFrame()` sem checar conclusão da GPU (confirmado pela sonda de `10.30`). Em vez dela, `BufferCacheRuntime` mantém uma fila de retenção guardada por tick real da GPU (**`render_buffer_retention`**, no molde já validado de `WfiTargetRetention`, `render_view.h:1224–1309` e `vk_buffer_cache.cpp:477–503, 896`):
     1. Em `BufferCache::DeleteBuffer` (`buffer_cache.h:4013–4020`), sob `e2-3`, `runtime.RetainCommandBuffer` move o `Vulkan::Buffer` para `render_buffer_retention`: se `!render_thread->CaughtUp()`, entra em estado `WaitingRender` com `retire_packet = render_thread->Posted()`; se `CaughtUp()`, entra direto em `WaitingGpu` com `gpu_tick = scheduler.CurrentTick()`.
     2. Em `TickFrame()` (que já chama `CatchUpRender(Submit)` antes, `vk_rasterizer.cpp:4522`) e na coleta periódica em `E`, toda entrada `WaitingRender` com `render_thread->Played() >= retire_packet` lê `tick = scheduler.CurrentTick()` **depois** de observar `Played() >= retire_packet` (como `R` grava o pacote `P` no `scheduler` antes de avançar `Played()` para `P`, `tick` é garantidamente `>=` o tick de gravação do pacote `P`) e transita para `WaitingGpu(gpu_tick = tick)`.
     3. Antes da coleta em `TickFrame()`, chama `scheduler.RefreshCommandCapture()` (`master_semaphore->Refresh()`, `vk_scheduler.h:262–264`), e destrói uma entrada **somente** quando `state == WaitingGpu` e `scheduler.IsFree(entry.gpu_tick)` (`KnownGpuTick() >= gpu_tick`, `vk_master_semaphore.h:42–44`) retornar `true`. Assim o recurso sobrevive a qualquer atraso da GPU (>8 quadros).
     4. No fechamento (E1 Fases 3 → 4): Fase 3 (`render_thread->Stop()`) esgota os pacotes pendentes; Fase 4 (`scheduler.Finish()` / `device.WaitIdle()`) espera a GPU concluir todos os ticks; só **depois** do `WaitIdle()` `render_buffer_retention.ClearAfterIdle()` destrói o restante.
     5. **Teste obrigatório em `frame-stats-harness`:** relógio sintético de GPU atrasada — buffer deletado no pacote `P` permanece vivo enquanto `Played() < P`, permanece vivo após `Played() >= P` mesmo após 20 `TickFrame()` enquanto `IsFree(gpu_tick) == false`, e só é destruído quando `IsFree(gpu_tick)` vira `true` ou após `Stop()` + `WaitIdle()`.
   - **Dono e reciclagem de `guest_descriptor_queue` (verificado no código):** acesso estritamente serializado, sem escritor concorrente: (a) draws postados gravam só em `GPURender`; (b) draws emprestados (`LendDraw`, `vk_rasterizer.cpp:1449–1465`) já fazem `CatchUpRender(LendDraw)` e rodam na própria `GPURender` com `E` parado; (c) compute (`DispatchCompute`, `vk_rasterizer.cpp:3193`) já faz `CatchUpRender(DispatchCompute)` na entrada e roda em `E` com `R` parado; (d) `guest_descriptor_queue.TickFrame()` (`vk_rasterizer.cpp:4522–4525`) já roda após `CatchUpRender(Submit)`. Isso elimina `SeekInDraw`, `RangeWriter` entre threads, `continuation->draw_start` e `CatchUpSite::DescriptorRoom` sem criar corrida com compute nem com `LendDraw`.

5. **Régua de desempenho e contabilidade (`10.30`):**
   - No FE, ~9 ms/s de espera de slot dentro de `TryPostDraw` (`307 ms/s`) também aparecem na parcela de espera (`109,3 ms/s`), dando soma líquida de `~407 ms/s` (sem dupla contagem).
   - O `30,3 → 21,6 ms` de `10.28` vale como referência de remoção de draws inteiros (justifica a prioridade de E2); os alvos de `22–24 ms` (Ocarina) e `30 FPS` (FE) seguem **hipóteses** a medir degrau contra degrau (`off` vs `e2-1-state` vs `e2-1` → `e2-2` → `e2-3`), conferindo tempo de quadro, cauda (`1% low`, `>40 ms/min`), espera dos núcleos do jogo e custo por draw. Para E5, os despertares do ETL (`9.5`) indicam onde investigar e ainda precisam de atribuição direta à trava antes do desenho.

### 10.32 Relato: recusa de remapeamento na janela (último resíduo de E1-A-B2, 10.26) (codador, 2026-11-27; sobre `8a2aa818`)

```text
Item: E1 Parte A, último resíduo de E1-A-B2 (parecer 10.26), pelo desenho do planejador no pedido. Commits: `8a2aa818..` (4 commits; o último é este relato). Relato: `critical-path-study.md` 10.32.
Harnesses: frame-stats-harness: 543 casos / 1344516 asserções nos três builds (-O2, TSan, ASan+UBSan; 3 casos novos e 1 reescrito `[session-lifecycle]`, 30 na tag); command-list-harness (inclui o `memory_manager.h` real): saída 0, com o fmt 12 da pasta do `msvc-check`; policy-harness: 106 casos / 1694 asserções (seis builds) e as seleções de 1 caso; `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `session-lifecycle-mutants.py` 94 de 94 derrubadas por asserção (9 novas, abaixo; em três execuções, `disarm-keeps-draw-thread` derrubado na 1ª lista e sozinho 3 de 3, ver abaixo); controle 0 de 30; controles do executor 11 de 11; `service-stop-mutants.py` 16 de 16 (não tocado).
msvc-check: 9 arquivos, 7 verificados, 0 parciais, 1 não verificado (`device_memory_manager.inc`; o incluidor `gpu_device_memory_manager.cpp` com `--all-lines`: 0 achados), 1 falha (`nvhost_as_gpu.cpp`: o clang 18 cai em `WrapVariable` de `NativeRemap`, como na base, 10.25; `g++ -fsyntax-only -Wall -Wextra -Wshadow -Wconversion`: nenhum aviso nas linhas tocadas), 0 achados.
Não compilou na nuvem: `memory_manager.cpp`, `device_memory_manager.inc` (só `msvc-check`), `nvhost_as_gpu.cpp` (só `g++ -fsyntax-only`).
Só o Windows confirma: `refused_remaps=` na linha `[SessionLifecycle]` (esperado 0 quase sempre); havendo recusa, um `[SessionLifecycle] ... refused during the shutdown` por potência de dois.
Custo esperado: nenhum caminho por draw tocado. Fora da janela, `Tegra::MemoryManager::Map` e `DeviceMemoryManager::Map` fazem uma carga acquire da janela e um desvio a mais; os caminhos fixos e de remapeamento do `nvhost_as_gpu` perguntam antes e o `Map` pergunta de novo (duas cargas); `AllocateSpace` fixo, duas. Não medido.
Lacunas locais decididas: ver abaixo.
Parei por: um ponto de STOP (`HeapMapper::Map`, abaixo); fim da entrega.
```

- **Portões (verificado por leitura):** `Core::DeferredUnmapQueue::RefuseOverlap` (`deferred_unmaps.h:86`) lê a fila sob a trava folha dela e conta por `SessionLifecycle::NoteRefusedRemap` (`session_lifecycle.h:394`), fora da trava. Entradas: `Tegra::MemoryManager::Map` (`memory_manager.cpp:295`, devolve 0) por `RefusesRemap` (`:285`, contra `Unmap`/`MapSparse` retidos); `DeviceMemoryManager::Map` (`device_memory_manager.inc:239`, devolve `false`, contra `Unmap`/`Free` retidos, antes de `mapping_guard`); `nvhost_as_gpu` com `NvResult::Busy` antes de mudar estado ou fixar handle: `AllocateSpace` fixo (`nvhost_as_gpu.cpp:375`, contra o `Free` de VA retido por `RefusesVaReuseLocked` `:413` e contra o GMMU), `ModifyKind` (`:565`), `NativeRemap` (`:597`, na validação, antes de copiar estado), `Remap` (`:683`, antes do `PinHandle`; as entradas anteriores ficam, como no `BadValue` de antes), `MapBufferEx` remapeamento (`:723`) e fixo (`:743`; o cálculo de `size` subiu para antes do `PinHandle`, sem dependência dele).
- **STOP (comportamento antigo mantido): `HeapMapper::Map` (`heap_mapper.cpp:61`).** O `DAddr` que ele devolve não tem valor de falha, e `NvMap::PinHandle` (`nvmap.cpp:207`) o entrega sem conferir a `MapBufferEx`, `Remap` e `NativeRemap`, que mapeariam o VA da GPU para `DAddr` 0. Por leitura, o caso comum já não perde nada: o `Unmap` retido deixa a contagem em `m_mapped_ranges`, o `Map` soma, o dreno tira um e o mapeamento novo fica; o `DAddr` é fixo para o mesmo `VAddr` e o mesmo ASID, então não troca memória. A corrida de 10.25 (corpo que entrou antes da janela, `Unmap` aninhado da SMMU retido, `Map` no mesmo `VAddr`) agora para no `DeviceMemoryManager::Map`, cujo `false` o `HeapMapper` ignora: fica a tradução antiga, idêntica, até o dreno.
- **Sem portão, por não haver reuso (verificado por leitura):** `DeviceMemoryManager::Allocate` e o alocador de pin (o `Free` retido segura a faixa); `DeviceMemoryManager::AllocateFixed` (`device_memory_manager.h:58`, sem chamador em `src/`); `AllocateSpace` e `MapBufferEx` não fixos (`nvhost_as_gpu.cpp:778`: o alocador de VA segura a faixa); `MapSparse` (retido na mesma FIFO; a ordem do dreno dá o resultado certo). Os `Map` de `nvmap.cpp:173` (pin no GMMU) e `:226` (SMMU) ignoram a recusa; só o portão de dentro os cobre, e pelos alocadores eles não sobrepõem faixa retida.
- **Lacuna decidida (aviso):** `LOG_WARNING` pelo sink do ciclo de vida na 1ª, 2ª, 4ª, 8ª... recusa da sessão, com a contagem; não é violação.
- **Lacuna decidida (verificação e `Map` não atômicos):** uma liberação que entra na fila entre a pergunta e o `Map` veio depois dele; o dreno apagar o mapeamento é a ordem certa.
- **Retirada (teste):** o caso de 10.19 "a Map over a held GPU VA Unmap is written; the held Unmap runs at the drain" afirmava o comportamento que 10.26 condenou; virou o caso (b).
- **Testes:** reais o `SessionLifecycle`, a fila e a lista de donos; modelos da SMMU, do VA da GPU e do alocador de VA com o portão escrito como o real. (a) `AllocateSpace` fixo no mesmo endereço e por cima dele, com o `Free` retido: 6 recusas, 3 avisos, o `Free` roda uma vez no dreno e o endereço volta a valer depois; (b) `Map` no VA da GPU e na SMMU sobre liberação retida: recusados, a lista segue lida e o dreno desmapeia só o antigo; (c) mapas e reserva vizinhos, dos dois lados: aceitos; (d) fora da janela (rodando, e com a janela fechada cedo e pedidos ainda na fila): nada recusado. Mutação da correção (`refuse-never`) derruba (a) e (b); `refuse-outside-window`, (d); `refuse-any-held` e `overlap-inclusive`, (c). Mutantes novos: `refuse-never`, `refuse-outside-window`, `refuse-any-held`, `refuse-unnoted`, `overlap-inclusive`, `refused-uncounted`, `refused-silent`, `refused-not-rate-limited`, `summary-refused-missing`. Surpresa: um `REQUIRE` dentro da fase, sob o `REQUIRE(Shutdown(...))`, vira exceção e erro do executor (não morte por asserção); trocado por `CHECK`. E um caso novo que roda um `MapSparse` antes da janela sem conferir `UnmapBodiesInFlight() == 0` travava sob `enter-not-counted` (contador negativo, `BeginUnmapDeferral` espera para sempre); entrou o `REQUIRE` que os casos de 10.23 já usam. Não determinístico, fora do tocado: numa execução inteira, `disarm-keeps-draw-thread` saiu como erro do executor (abort -6 depois de 3 asserções falhas no caso concorrente de TSan de 10.7), e nas outras duas inteiras e em 3 de 3 sozinho foi derrubado por asserção; a lista seguinte rodou por nome (70 de 70).
- **Não reproduzido nem medido:** nada roda o fechamento na nuvem.

### 10.33 Parecer do último delta de E1-A-B2 sobre `9dfe1576` (revisor, 2026-11-26)

**O E1 segue aberto.** A proteção recusa a nova reserva quando já existe uma liberação pendente. Falta o caso em que um único pedido libera uma faixa e logo pede outro mapeamento para o mesmo endereço.

Nesse caso, a validação inicial aceita o lote. A primeira operação deixa a liberação pendente, a segunda é recusada, e o serviço pode confirmar o pedido inteiro como concluído. O jogo pode usar o endereço acreditando que a memória nova está disponível, enquanto a GPU ainda enxerga a antiga. Uma sonda confirmou a divergência entre o registro do serviço e a memória que estaria visível. O efeito em jogo segue sem confirmação.

Para completar o fechamento, eu recusaria o lote conflitante inteiro antes que ele altere qualquer faixa ou referência. O critério é simples: o pedido só pode informar sucesso se o mapeamento aceito for o que a GPU de fato enxergará. Conferir um lote que libera e remapeia a mesma faixa e outro que modifica faixas vizinhas.

### 10.34 Relato: E2-1 como experimento (codador, 2026-11-27; sobre `fc85d6d6`)

O pedido citava `10.33` como rótulo; o revisor já o usou (parecer de E1-A-B2), e este é o seguinte livre.

```text
Item: E2-1 (10.29.1, com o fechamento de 10.31 itens 1, 2 e 5), experimento atrás de `e2_draw_path=off|e2-1-state|e2-1`, padrão `off` (`AGENTS.md` 4.1). Commits: `fc85d6d6..` (6 commits; o último é este relato). Relato: `critical-path-study.md` 10.34.
Harnesses: frame-stats-harness: 550 casos / 1346560 asserções nos três builds (-O2, TSan, ASan+UBSan; 7 casos novos `[e2-draw-path]`); policy-harness: 107 casos / 1749 asserções (seis builds; 1 caso novo) e as seleções de 1 caso; back-stats-harness: 48 casos / 1278 asserções (seis execuções); command-list-harness (compila o `maxwell_3d.h` real): saída 0, com o fmt 12 da pasta do `msvc-check`; `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `e2-draw-path-mutants.py` 28 de 28 derrubadas por asserção (controle 0 de 7; controles do executor 11 de 11); `policy-harness/mutants.py` por nome, 6 de 6 (`e2-*`; controle 0 de 109).
msvc-check: 11 arquivos, 11 verificados, 0 parciais, 0 não verificados, 0 falhas; 0 achados.
Não compilou na nuvem: `vk_rasterizer.cpp`, `vk_graphics_pipeline.cpp`, `maxwell_3d.cpp` (só `msvc-check`, inteiros); `back_thread_stats.cpp` pelo back-stats-harness.
Só o Windows confirma: o A/B de 10.31 item 5 (`windows-pending.md`); `[E2DrawPath]` uma vez no log; o trecho `e2_draw_path=` na linha `Render thread`, com `full compares` perto de 0; `E waited for R holding a cache lock` em 0 com `e2-1`.
Custo esperado com `off`: um OR por bind de constant buffer (`ProcessCBBind`); por draw postado, um bool a mais no pacote e o teste dele no `ApplyViewUpdate`, o leitor de página construído e não usado no `CaptureHandles` (dois ponteiros e dois contadores) e um teste por palavra lida, e o teste de `held` antes das duas tomadas da trava. Não medido.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Quem escreve os bindings que `FillStages` compara (verificado por busca de `const_buffers`, `shader_stages` e `state =` em `src/video_core` e `src/core`):** só `Maxwell3D::ProcessCBBind` (`maxwell_3d.cpp:877`; a nota em `:881`), chamado pelos registros `CB_BIND` dos 5 estágios (`maxwell_3d.cpp:586–594`) e pela macro HLE de bind (`macro.cpp:344`). `NoteHleMacroFields` só anota palavras de registro; ninguém atribui `state` inteiro. Os motores de vista são escritos por `ApplyViewUpdate`, mas nunca são o motor ligado que `Fill` lê. A troca de canal chega como semente (`vk_rasterizer.cpp:1670` e `:2665`), e o caminho inteiro limpa a máscara. Nenhum escritor ficou fora da máscara.
- **O que a render lê de `draw_state` num draw postado (verificado por busca de `draw_manager` em `renderer_vulkan/`, `texture_cache/`, `query_cache/` e `buffer_cache/`):** só `topology`, em `UpdateDynamicStates` (`vk_rasterizer.cpp:5075`), `UpdatePrimitiveRestartEnable` (`:5534`), `UpdateDepthBiasEnable` (`:5648`) e `vk_query_cache.cpp:1051` (pelo motor de vista). As outras leituras (`vk_pipeline_cache.cpp:675, 711, 1153`, `fixed_pipeline_state.cpp:106`, `buffer_cache.h:1161, 1655, 2531` e as de `TryPostDraw` e `Draw`) correm em E, no motor ligado. O pacote de `EndPostedPacket`, os syncs, a semente e o draw emprestado (o `CatchUpRender` dele sincroniza, porque todo pacote zera `synced_at_catchup`) levam o estado inteiro.
- **Ordem das travas (verificado por leitura):** em `TryPostDraw`, E só toma `buffer_cache.mutex`; nada entre a captura e a checagem de storage toma `texture_cache.mutex` (o lado de textura do `Configure` roda em R, em `PlayDraw`, `:2589`, só com a de texturas). Os outros lugares que tomam as duas seguem iguais: juntas por `std::scoped_lock` (`:1450`, `:3365`, `:4317` e `fence_manager.h`) ou em escopos separados. Com `e2-1`, a trava única vai de antes do `CaptureHandles` até a checagem de storage, logo depois da metade de E; é solta para o `CatchUpRender(DescriptorRoom)` e tomada de novo, e solta antes do `Fill`, do `Post` e do `CatchUpRender(StorageScatter)`.
- **Desvios do desenho (10.29.1), decididos pelo mais simples (`docs/roles/coder.md` 1):** (1) a checagem de storage sem scatter (só limpa o lote) subiu para antes do `Fill` e do `Post`, para a trava não atravessar o envio do pacote; com scatter, a espera e o flush ficam depois do envio, como antes. (2) A espera de espaço de descritores e o `TryReserveDraw` não mudaram de lugar: a espera solta e retoma a trava (contada em `relocked`); o `TryReserveDraw` e o `BeginPrepare` correm sob ela (o primeiro só lê contadores; o segundo gira só enquanto R submete, e R não toma essa trava, PD2-E4-B2). (3) A máscara cobre 5 × 32 bindings (`Regs::MaxConstBuffers` é 32, não 18); um bind de grupo HLE além dos 5 estágios marca `outside`, e o próximo pacote compara tudo, contado em `full compares`. (4) O leitor de página não usa ponteiro na página do shim de syncpoint (`OverlapsSyncpointShim`), cujas palavras o `Read<u32>` tira do gerenciador; o `ConfigureSplitImpl` não faz esse desvio.
- **O que ficou sem trava e por quê (experimento):** a máscara é escrita e lida pela thread que roda o motor (a mesma que já lê `state`). O ponteiro de página vale por uma captura: um remapeamento no meio lê a memória antiga, a mesma classe da leitura por palavra de antes (a prova de limpeza com `CommandMapGeneration` segue só nas tabelas e registros).
- **Testes (modelos, exceto o cabeçalho e o `ConstBufferInfo`, reais):** (a) oito draws postados `Lines → Triangles → Points → TriangleStrip`, duas voltas, com um modelo do lado da render (o `ChangePrimitiveTopology` e as tabelas de restart e depth bias copiados de `vk_rasterizer.cpp`, aparelho sem restart de lista): topologia, restart e depth bias mudam a cada draw, e o resto do estado só no sync; (b) binds em vários estágios e slots, um repetido e um ao mesmo valor: cada binding visitado uma vez, o delta igual ao da comparação inteira, a máscara limpa, 0 visitas sem bind, e o `outside`; (c) leitor contra a leitura por palavra em cada deslocamento de quatro páginas não contíguas no host (uma sem mapa, uma do shim), com as palavras que cruzam a página e a última palavra inteira, e a busca do ponteiro só na troca de página. Sem caso da trava única: a ordem é do rasterizador, que a nuvem não compila.
- **Não reproduzido nem medido:** ganho, imagem e espera dos núcleos (`Cache locks`, `OnCPUWrite`) dependem do Windows.

### 10.35 Relato: recusa do pedido inteiro na janela (E1-A-B2, 10.33) (codador, 2026-11-27; sobre `a779bda7`)

```text
Item: E1 Parte A, E1-A-B2, pelo parecer 10.33 (proposta do revisor aprovada pelo planejador). Commits: `a779bda7..` (5 commits; o último é este relato). Relato: `critical-path-study.md` 10.35.
Harnesses: frame-stats-harness: 554 casos / 1346722 asserções nos três builds (-O2, TSan, ASan+UBSan; 4 casos novos `[session-lifecycle]`, 34 na tag, cada um em `Remap` e `NativeRemap`); command-list-harness: saída 0, com o fmt 12 da pasta do `msvc-check` (`CMD_DIAG_INCLUDES`); policy-harness: 107 casos / 1749 asserções (seis builds) e as seleções de 1 caso; `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `session-lifecycle-mutants.py` 99 de 99 derrubadas por asserção (bateria inteira: o contrato de `RefuseOverlap` mudou; 5 novas); controle 0 de 34; controles do executor 11 de 11; `service-stop-mutants.py` 16 de 16.
msvc-check: 5 arquivos, 4 verificados, 0 parciais, 0 não verificados, 1 falha (`nvhost_as_gpu.cpp`: o clang cai como na base, 10.25 e 10.32; `g++ -fsyntax-only -Wall -Wextra -Wshadow -Wconversion`: nenhum aviso nas linhas tocadas de `nvhost_as_gpu.cpp`, `deferred_unmaps.h`, `memory_manager.h/.cpp`), 0 achados.
Não compilou na nuvem: `memory_manager.cpp` (só `msvc-check`), `nvhost_as_gpu.cpp` (só `g++ -fsyntax-only`).
Só o Windows confirma: `refused_remaps=` na linha `[SessionLifecycle]` (esperado 0); havendo recusa de lote, `GPU VA map batch refused during the shutdown`.
Custo esperado: nenhum caminho por draw tocado. Fora da janela, `Remap` faz uma carga acquire a mais por pedido (`DefersUnmaps`) e `NativeRemap` uma por pedido mais o teste do bool por entrada sem handle; o conjunto de liberações só é montado na janela. Não medido.
Lacunas locais decididas: ver abaixo.
Parei por: um ponto de STOP (despejo de `NvMap::PinHandle`, abaixo); fim da entrega.
```

- **Pontos de entrada com mais de um passo (verificado por leitura, linhas de `nvhost_as_gpu.cpp` depois da entrega):** `Remap` (`:659`) ganhou a pré-passagem na janela (`:670`): entrada sem handle soma a faixa às liberações do pedido; entrada com handle pergunta `RefusesRemap(..., &released)` (`:677`); `Busy` antes de qualquer `MapSparse`, `PinHandle` ou `Map`. `NativeRemap` (`:574`) já validava tudo antes de mudar estado; a validação passou a somar as entradas sem handle (`:621`) e a perguntar com elas (`:606`). `MapBufferEx` remapeamento (`:752`) e fixo (`:772`), `ModifyKind` (`:568`) e `AllocateSpace` fixo (`:378`) são um passo só de mapa, sem liberação no mesmo pedido: a pergunta de 10.32, antes de tudo, já é a validação inteira. `FreeSpace` (`:463`), `UnmapBuffer` (`:821`) e `UnmapNative4K` (`:244`) só liberam. `MapNative4K` (`:130`) e `MapNativeImage` (`:209`) reservam e mapeiam; o `AllocateSpace` fixo do primeiro pergunta pela mesma faixa nas duas filas, e o não fixo do segundo não sobrepõe faixa retida (o alocador a segura).
- **Correção a mais, no mesmo efeito (verificado por leitura):** o `Busy` do `MapBufferEx` vem antes do `PinHandle`, e `MapNative4K`/`MapNativeImage` desfaziam com `UnpinHandle` em qualquer falha: um pino a menos num pedido recusado. Agora não desfazem o pino no `Busy` (`:172`, `:234`).
- **Desvio (portão por entrada mantido em `Remap`, `:712`):** o pedido mandava tirar a aplicação parcial por entrada. Com a pré-passagem, ele só dispara quando a janela abriu depois dela ou outra thread reteve uma liberação no meio (o `Remap` não toma o `mutex` do dispositivo, como antes); tirá-lo faria o `Map` recusar por dentro e o lote informar sucesso. Fica, comentado, para o pedido não confirmar o que não aplicou.
- **Lacuna decidida (nome e aviso):** o aviso de recusa de lote diz `GPU VA map batch`; mesma contagem `refused_remaps`, mesma limitação por potência de dois. O `BadValue` no meio do `Remap` segue deixando as entradas anteriores, como antes (não é sucesso).
- **Resíduo declarado:** pedido que leu a janela fechada e a viu abrir no meio (a primeira liberação retida, o mapa seguinte recusado pelo portão por entrada) ainda volta `Busy` com as entradas anteriores aplicadas. Fechar exigiria que o pedido inteiro contasse como corpo em andamento e que os pontos de entrada aninhados soubessem disso (contrato da barreira de 10.23); sem caso em jogo.
- **STOP (comportamento de 10.32 mantido): despejo de `NvMap::PinHandle` (`nvmap.cpp:211`).** Quando a SMMU não tem espaço, o pino desmapeia handles da fila de desmapeamento até `Allocate` conseguir; a necessidade só aparece no meio do pedido. Na janela o `Free` fica retido, então a faixa despejada não volta e não há remapeamento sobre ela (sem divergência de registro), mas o laço esvazia a fila e segue chamando `unmap_queue.front()` com a lista vazia (comportamento indefinido, já fora da janela quando a SMMU enche). Não mexi: pede desenho. O STOP de 10.32 em `HeapMapper::Map` (`heap_mapper.cpp:61`) segue igual.
- **Observação, fora do escopo:** `Remap` lê `allocation_map` sem o `mutex` do dispositivo (de antes); `AllocateSpace` esparso em janela registra a reserva e retém o `MapSparse` (a GPU vê a faixa livre, não reservada, até o dreno; de 10.23).
- **Testes (modelos, com a fila, o `SessionLifecycle` e `RequestReleases` reais; `Remap` e `NativeRemap` modelados com o portão escrito como o real; registros só gravados em sucesso):** (a) lote que devolve a esparso e mapeia no mesmo endereço, e o mesmo com o mapa em parte e um mapa sem conflito antes: recusados inteiros, nada retido, pinos iguais, registros iguais ao que a GPU vê antes e depois do dreno, 2 avisos com `GPU VA map batch refused`; (b) lote misto com a última entrada sobre liberação retida de pedido anterior: recusado inteiro, as entradas anteriores não aplicadas; (c) lote sem conflito na janela, com mapas vizinhos de liberação do próprio lote e uma liberação depois de um mapa da mesma faixa: aplicado inteiro, as duas liberações retidas, registros iguais à GPU depois do dreno; (d) fora da janela: aplicado de uma vez. Mutação da correção: `batch-no-prepass` (o `Deferring` falso: sem pré-passagem nem liberações) derruba (a) e (b); `batch-releases-ignored` e `batch-release-not-added`, (a); `batch-skips-held` (com liberações, sem olhar a fila), (b); `batch-always-refused`, (c); `refuse-outside-window`, os casos de 10.32 (d).
- **Não reproduzido nem medido:** nada roda o fechamento na nuvem.

### 10.36 Parecer do delta de E1-A-B2 sobre `af6a0b81` (revisor, 2026-11-27)

**O E1 segue aberto.** Com o fechamento já em curso, os dois tipos de pedido recusam o lote conflitante antes de mudar a memória. Ainda há um caso quando o fechamento começa entre a validação e a aplicação. A liberação fica pendente e o novo mapa é recusado. O serviço ainda pode registrar o novo mapa e informar sucesso. A GPU continua enxergando a memória antiga. No outro tipo de pedido, a mesma mudança de fase pode deixar parte do lote aplicada e devolver erro.

Para fechar, o pedido inteiro precisa seguir a mesma regra do início ao fim. Eu encerraria a entrada de novos pedidos de remapeamento e deixaria os já aceitos terminarem sob a regra anterior antes de começar a reter liberações. O caso decisivo é iniciar o fechamento depois de validar o lote e antes de aplicar a primeira alteração. A resposta e o estado da memória precisam concordar.

A sonda usou a fila e o registro de mapeamentos reais com a execução do pedido modelada. Confirmou a divergência, ainda sem confirmação em jogo. O defeito anterior na tentativa de recuperar espaço quando a memória de endereçamento encheu fica para investigação separada.

### 10.37 Desenho fechado de `E2-2` (pelos `ms/s` de `10.24`) e diagnóstico + desenho do fix de `D1` (Neon, 2026-11-27; sobre `7d5026f`)

#### 10.37.1 Ranking real de `E waited for R (spin + sleep)` em `10.24` (`226a9cf`, Ocarina `140111` e FE `140806`)

Medido nas linhas `Render thread` de `10.24` (sem dupla contagem):

| Sítio (`E waited for R`, spin + sleep, `ms/s`) | Ocarina (`140111`) | FE (`140806`) | Chamadas/s (Ocarina / FE) | Causa raiz verificada no código |
| --- | --- | --- | --- | --- |
| `lend draw` + `parked for lent body` | `1,8 + 13,7–15,9` (**`15,5–17,7`**) | `45,1–46,1 + 23,0–23,5` (**`68,6–69,1`**) | `845–951/s` / `252–293/s` | **91% no FE (`267/s`) e ~99% no Ocarina são `samples_budget_refused`!** (`27/s` no FE são `handle table GPU-modified` com `Finish` `14,6 ms/s`) |
| `query` catch-ups | **`19,7–29,1`** (`2,5–8,0` sono) | `0,4–0,5` | `1.635–1.724/s` / `132–134/s` | **`samples_budget_refused` (`2.016–2.033/s` no Ocarina!)** — trava no limite de `256` passos embora `Sample segments` tenha **`0/s` drenos** |
| `memory flush` catch-ups | **`21,2–22,6`** (`4,5–5,1` sono) | `0,0` | `594–600/s` / `2–3/s` | `FlushRegion` / `FlushRegionForRead` / leituras de lista em `E` |
| `blit or copy` catch-ups | `0,5–0,8` | **`13,1–13,8`** (`0,9–1,0` sono) | `143–148/s` / `298–302/s` | `AccelerateSurfaceCopy` / `AccessAccelerateDMA` / `AccelerateInlineToMemory` (`vk_rasterizer.cpp:4724, 4733, 4782`) |
| `wait for idle` catch-ups | `5,1–5,3` | `0,0` | `966–993/s` / `0/s` | `WFI refused other sync` (`1.402–1.457/s`) |
| `draw slot` + `packet slot` | `2,0–2,9` | `2,8–2,9` | high-water `63/64` | Anel de 64 slots (menor que o topo) |
| **Total `E waited for R`** | **`66,5–80,0 ms/s`** | **`85,6–87,1 ms/s`** | | **`DrawIndirect`, `DescriptorRoom` e `StorageScatter`: `0/s` nos dois jogos!** |

**Retirada sobre `10.29.2`:** `DrawIndirect` e `DescriptorRoom` deram **`0/s` em Ocarina e FE** (`10.24`), então saem da prioridade de `E2-2`. O grande gargalo comum de `E → R` nos dois jogos é **`samples_budget`** (**`~55 ms/s` no FE** e **`~35–47 ms/s` no Ocarina**!).

#### 10.37.2 Desenho de `E2-2` (atrás de `e2_draw_path=e2-2`, incluindo `e2-1` ou `e2-1-state` conforme o A/B de `E2-1`)

Duas mudanças cirúrgicas, ambas verificadas no código:

1. **`E2-2a` — Não cobrar nem preparar `ZPassPixelCount64` quando `zpass_pixel_count_enable == 0` (`vk_rasterizer.cpp:2030, 2495, 2587, 3036`):**
   - Hoje `TryPostDraw` (`:2030`) cobra `-1 slice` e `-1 bank_slot` em `samples_budget` em **100% dos draws** (`102.533/s` no FE, onde `Sample segments` só tem `110/s` reports, `1/s` pacote de 256 passos e `0/s` drenos!), fazendo `room.slices` bater em `Margin (1)` `267 vezes/s` no FE e mandando draws comuns por `LendDraw` (`45,1 ms/s` + `~15 ms/s` parked!).
   - Verificado em `query_cache.h:204–216` e `vk_query_cache.cpp:332–339`: quando `regs.zpass_pixel_count_enable == 0`, `CounterEnable(ZPassPixelCount64, false)` chama apenas `PauseCounter()` (`EndQuery` + `ledger.Pause()`), que **nunca aloca fatia, nunca aloca slot de banco, nunca sela e nunca drena**. O mesmo vale para `Clear` (`TryPostClear:2495` / `ClearOn:3036`).
   - **Mudança:** sob `e2-2`, só chamar `samples_budget.TryReserveDraw` / `TryReserveClear` em `E` e `query_cache.PrepareCounter(ZPassPixelCount64)` em `R` quando `regs.zpass_pixel_count_enable != 0`. `CounterEnable(..., false)` continua rodando em `R` normalmente para pausar se o draw anterior estava ativo.
   - **Alvo previsto (hipótese):** **FE** `samples_budget_refused` `267/s → ~0/s` (**`−45` a `−55 ms/s` em `GPUBack`**, ~1,5–2,0 ms/quadro no FE); **Ocarina** elimina a cobrança fantasma nos ~60% de draws com `zpass_pixel_count_enable == 0`.

2. **`E2-2b` — `SamplesPostBudget` antecipa e paga selos por limite de `256` passos/relatórios em `R` (`render_view.h:1535–1696, 1774–1776`, `vk_query_cache.cpp:526–589`):**
   - No Ocarina (`10.24`), `414/s` selos por `256` passos e `65/s` por reset em cauda cheia ocorrem com `0/s` drenos, mas `SamplesPostBudget` recusa em `room.slices <= 1` e dispara `1.700/s` `CatchUpRender(Query)` (`19,7–29,1 ms/s`) + `LendDraw`.
   - Verificado em `vk_query_cache.cpp:540–589`: quando `ledger.InFlight() < MaxPackets` e `!diagnose_values`, `Checkpoint()` em `R` **não toma `buffer_cache.mutex` nem `texture_cache.mutex`, não chama `Drain()` nem `Finish()`, e usa só `scheduler` + `compute_pass_descriptor_queue`** (ambos de posse exclusiva de `R` enquanto `R` roda, e executando antes do lock de `texture_cache` em `vk_rasterizer.cpp:2580–2589`).
   - **Prova do invariante (zero dreno em `R`):**
     - Quando `!diagnose_values`, `room.packets > Margin + 1` e `room.bank_slots > Margin`: se `room.slices <= Margin` (em `TryReserveStep` ou `TryReserveReset`), o orçamento **paga 1 pacote (`--room.packets`) e recarrega `room.slices = MaxSlices`**, **sem** zerar `room.reports`, **sem** limpar `room.regions` (mantido como superconjunto) e **sem** desligar `room.tail_has_report` (conservador). Análogo para `room.reports <= Margin` em `TryReserveQuery`: paga `--room.packets` e recarrega `room.reports = MaxReports` (sem mexer em `room.slices` nem `room.regions`).
     - Pela desigualdade `floor((init + R_steps) / 256) <= floor((init + B_steps) / 255)` (e `257` vs `256` em relatórios), o número real de selos em `R` nunca excede os pacotes pagos pelo orçamento → `ledger.InFlight()` nunca atinge `MaxPackets (64)` e `samples_drains_in_posted_packet` permanece **estritamente 0**.
     - `SealOnRenderIsDefect` (`render_view.h:1774`) passa a aceitar `SealCause::Slices`, `SealCause::Reset` e `SealCause::Full` sob `e2-2` (mantendo `SealCause::Other` e `samples_drains_in_posted_packet == 0` como erro duro!). Com `diagnose_values == true`, o orçamento mantém o comportamento conservador antigo.
   - **Alvo previsto (hipótese):** **Ocarina** derruba os `1.700/s` `CatchUpRender(Query)` e `845–951/s` `LendDraw` (**`−30` a `−40 ms/s` em `GPUBack`**, ~1,0–1,5 ms/quadro no Ocarina).
   - **O que derruba `E2-2`:** qualquer `samples_drains_in_posted_packet > 0`, `SealCause::Other > 0`, erro de occlusion/queries/imagem, ou queda de `E waited for R` < 30 ms/s nos dois jogos.
   - **Verificação na nuvem:** casos puros de `SamplesPostBudget` em `frame-stats-harness` (incluindo o caso adversarial onde `R` está atrasado nos passos reais e sela só depois do wrap do orçamento, provando `real_seals <= budget_paid_packets` e `in_flight < MaxPackets`, mais o caso `zpass_pixel_count_enable == 0` consumindo 0 fatias/slots e `diagnose_values == true` recusando no limite) + mutantes + `msvc-check` (0 achados).

*(Após `E2-2a+b`: se ainda restar parada relevante em `E → R`, os alvos seguintes medidos são `memory flush` `21–23 ms/s` no Ocarina e `blit or copy` `13–14 ms/s` + `handle table GPU-modified` `14,6 ms/s` no FE.)*

#### 10.37.3 Diagnóstico e desenho do fix de `D1` (`landings over held CPU writes` ≠ 0, `draw-path-plan.md` 32.216)

- **Causa raiz verificada nos logs (`10.24`) e no código (`buffer_cache.h:175, 633–692, 832`):**
  - **100%** dos avisos `[ReadBack] landed ... bytes over CPU writes still held` no Ocarina (`40–66`/relatório, até `51 KB`) e no FE (`60–65`/relatório, até `27 KB`) são de entradas **`early`** pousadas fora da operação de sincronia (`BufferCache::TickFrame:175` e `BufferCache::ReadTrapFlushArea:832`) **sem aplicar antes as escritas seguradas da CPU (`Core::GPUDirtyMemoryManager`)**.
  - Como `held_write_answer=mirror` (e `last_address` em `memory.cpp:967`) segura a escrita da CPU sem chamar `OnCPUWrite` → `read_downloads.Replace`, `LandReadDownload` grava bytes mais velhos da GPU por cima dos bytes novos da CPU em memória do convidado (`buffer_cache.h:662`).
- **Correção exata (classe: contrato/coerência, sem custo por draw):**
  1. Em `RasterizerVulkan::TickFrame()` (`vk_rasterizer.cpp:4535`, fora dos locks de cache), chamar `gpu.InvalidateGPUCache()` uma vez por quadro **antes** do bloco de `buffer_cache.mutex` (`RecordEarlyDownloads` + `buffer_cache.TickFrame`), aplicando as escritas seguradas (via `OnCPUWrite` → `read_downloads.Replace`) antes de pousar ou gravar cópias `early`.
  2. Em `BufferCache::LandReadDownload()` (`buffer_cache.h:633–691`), consultar `SessionDirtyGuardRegistry()` **sempre** (não apenas com estatísticas `medio` ligadas; só roda nos ~23–145 pousos/s, 4 guardas sem disputa):
     - **Se `entry.early == true` e qualquer subfaixa do pouso cruza `ForEachHeld`:** **descartar o pouso dessa entrada `early`** (sem `WriteBlockUnsafe` e sem `gpu_modified_ranges.Subtract`, devolvendo o staging ao `async_buffers_death_ring` e contando em `read_early_dropped_over_held`). Exato para escritas de 1 byte e qualquer `held_write_grain`: os bytes ficam `gpu_modified` e armados, e uma leitura real passa pela operação de sincronia (que chama `InvalidateGPUCache()` antes).
     - **Se `entry.early == false`** (leitura ativa em `FinishRead`, após `OnCPURead` já ter chamado `InvalidateGPUCache()`): se outra thread escreveu durante a espera da GPU (`over_held != 0`), continuar contando e logando em `read_back_landed_over_held` e pular a escrita sobre a interseção segurada (não sobrescrever os bytes novos do convidado).
- **Verificação:** teste puro no `frame-stats-harness` provando que (a) entrada `early` sobre escrita segurada não altera a memória do convidado nem remove `gpu_modified_ranges`, liberando o staging e incrementando `read_early_dropped_over_held`; (b) entrada `early` sem sobreposição pousa normalmente; no Windows (`medio`), `landings over held CPU writes` cai para **0** (com `read_early_dropped_over_held` contado na linha `Read back early`).

### 10.38 Adendo final de E1-A-B2 (fecha `10.36`): barreira em dois passos para pedidos de mapa/remapeamento (Neon, 2026-11-27; sobre `f1bf2a4`)

Fecha a transição entre validação e aplicação apontada em `10.36` para **todos** os pedidos de mapa/remapeamento folha do `nvhost_as_gpu`, garantindo que nenhum pedido muda de regra no meio:

1. **Barreira em dois passos em `SessionLifecycle` (`src/video_core/session_lifecycle.h:333–418`):**
   - Acrescentar `std::atomic<bool> block_map_requests{false}` e `std::atomic<std::uint32_t> in_flight_map_requests{0}`, com o guarda RAII `MapRequestGuard EnterMapRequest() noexcept` (protocolo idêntico ao `EnterUnmapBody`: `in_flight_map_requests.fetch_add(1, seq_cst)` → se `block_map_requests.load(seq_cst)`, chama `LeaveMapRequest()` e devolve guarda desengajado; caso contrário devolve engajado, e o destrutor faz `fetch_sub(1, seq_cst)` + `notify_all()` no `1 → 0` se `block_map_requests`).
   - Em `BeginUnmapDeferral()`:
     1. **Passo 1 (fecha entrada de novos mapas e drena os já aceitos sob a regra normal):** `block_map_requests.store(true, seq_cst)` e espera `in_flight_map_requests == 0` (`in_flight_map_requests.wait(...)`). Enquanto espera, `defer_unmaps` **ainda é `false`**.
     2. **Passo 2 (só depois de `in_flight_map_requests == 0`):** `defer_unmaps.store(true, seq_cst)` e espera `in_flight_unmaps == 0` (como antes).
   - Em `EndUnmapDeferral()` e `Reset()`: zera `defer_unmaps` e `block_map_requests` (e reseta `in_flight_map_requests` em `Reset()`).

2. **Entrada única nos 5 métodos folha de mapa/remapeamento em `nvhost_as_gpu.cpp` (`AllocateSpace:350`, `ModifyKind:550`, `NativeRemap:574`, `Remap:659`, `MapBufferEx:728`):**
   - Verificado por leitura: nenhum desses 5 métodos chama outro deles (**zero recursão**). `MapNative4K` (`:130`), `ReserveNativeSparse4K` (`:182`) e `MapNativeImage` (`:209`) chamam `AllocateSpace` e `MapBufferEx` em sequência — se o fechamento abrir entre os dois, `MapBufferEx` retorna `NvResult::Busy` antes de pinar, e `:172`/`:234` já não desfazem pino inexistente e chamam `FreeSpace(release)`.
   - No topo de cada um dos 5 métodos (antes de `scoped_lock lock{mutex}` e antes de alterar qualquer tabela/pino/GMMU):
     ```cpp
     const auto map_request = VideoCommon::SessionLifecycle::Global().EnterMapRequest();
     if (!map_request) {
         VideoCommon::SessionLifecycle::Global().NoteRefusedRemap("GPU VA map request", 0, 0);
         return NvResult::Busy;
     }
     ```
   - **Garantias:**
     - Todo pedido que recebeu guarda engajado executa inteiro com `defer_unmaps == false` do começo ao fim (nenhuma liberação vira retida no meio, nenhum `gmmu->Map` falha em silêncio, registro do serviço e memória da GPU concordam 100%).
     - Todo pedido novo após o início da Fase 1 recebe `NvResult::Busy` imediato, sem tocar `gmmu`, `nvmap`, alocadores ou mapas do serviço, contado em `refused_remaps` e avisado por potência de dois.
     - **Sem deadlock:** `BeginUnmapDeferral()` (`core.cpp:525`) não segura nenhum mutex de dispositivo/serviço; os pedidos já aceitos correm com `defer_unmaps == false` (regra normal) e terminam sem esperar a Fase 1.
     - **Simplificação segura:** os portões `RefuseOverlap` internos de `Tegra::MemoryManager::Map` e `DeviceMemoryManager::Map` permanecem como defesa em profundidade (para chamadores fora de `nvhost_as_gpu`); a pré-passagem `RequestReleases` e o portão por entrada em `Remap`/`NativeRemap` deixam de ser alcançáveis na janela (podem ser removidos ou mantidos simplificados).

3. **Verificação na nuvem (`src/tests/video_core/session_lifecycle.cpp`, `-O2`, TSan, ASan+UBSan + mutantes em `session-lifecycle-mutants.py` + `msvc-check`):**
   - **Caso decisivo de `10.36` (para `Remap` e `NativeRemap`):** thread A entra em `EnterMapRequest()`, valida lote que libera e remapeia a mesma faixa e para numa barreira antes da primeira alteração; thread B chama `BeginUnmapDeferral()` (liga `block_map_requests` e bloqueia em `in_flight_map_requests == 1` mantendo `IsDeferringUnmaps() == false`); thread C tenta novo lote e recebe `Busy` imediato (`refused_remaps == 1`, zero mutação); barreira solta thread A, que aplica todo o lote com sucesso (`Success`, estado da GPU == registro do serviço) e sai do guarda; só então thread B desbloqueia e abre `defer_unmaps == true`.
   - Mutantes dedicados: não bloquear em `in_flight_map_requests`, abrir `defer_unmaps` antes de drenar `in_flight_map_requests`, ignorar `!map_request`, não limpar `block_map_requests` em `EndUnmapDeferral`.

### 10.39 Relato: A/B do experimento `e2_draw_path` (E2-1, 10.34) no Ocarina e no FE (testador, 2026-11-27; build `130b9023`)

Build `130b9023`, Release, perfil `medio`. Os braços com a sonda rodaram com `EDEN_POLICY=e2_draw_path=e2-1-state` e
`=e2-1` (log `custom`). Ocarina embaixo da sacada (`ocarina-under-balcony.json`), uma partida por braço. FE na praça
(`fe-plaza.json` pelo `fe_arm.py`, `debug-server.md` 4.9), duas rodadas alternadas `off`, `e2-1-state`, `e2-1`.
Janela de 30 s, do `quit` − 36 ao `quit` − 6 (5 a 35 s depois do `wait_stable`); `perf_report.py --from/--to`. As
linhas de relatório são a média dos 7 ou 8 relatórios da janela. Tempos em segundos de log. "Chegada" é o primeiro
relatório `Back thread` com 100 draws/s ou mais; ele cobre os 4 s anteriores. Logs `20261127-0646..0731` no zip
`9795ade` do branch `logs` (`2026-11-27/vibeden-logs-20261127-073726.zip`).

**Ocarina** (06:46 a 06:51):

| Braço | janela (s de log) | quadro (ms, média / mediana / p95) | `1% low` | `>40 ms/min` | `Threads:` trabalho front / back / render (+giro render) | game | `OnCPUWrite` espera (us/s) | imagem |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `off` | 59,8–89,8 | 30,2 / 30,0 / 33,3 | 25,9 | 2 | 46,9 / 79,2 / 36,5 (+37,4) | 88,9 | 109 524 | certa |
| `e2-1-state` | 55,4–85,4 | 30,0 / 29,7 / 33,2 | 26,8 | 0 | 48,0 / 78,8 / 37,4 (+36,6) | 87,8 | 113 009 | certa |
| `e2-1` | 56,4–86,4 | 30,5 / 30,2 / 33,5 | 25,5 | 6 | 47,0 / 78,2 / 37,0 (+36,6) | 87,6 | 148 113 | certa |

**FE** (07:19 a 07:31; a 1ª linha de cada braço é a rodada 1):

| Braço | chegada → janela (s de log) | quadro (ms, média / mediana / p95) | `1% low` | `>40 ms/min` | `Threads:` trabalho front / back / render (+giro render) | game | `OnCPUWrite` espera (us/s) | imagem |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `off` | 33,9 → 46,3–76,3 | 39,2 / 39,0 / 44,6 | 21,5 | 654 | 40,9 / 70,2 / 28,9 (+38,7) | 64,5 | 825 610 | certa |
| `off` | 33,7 → 48,4–78,4 | 40,9 / 40,5 / 49,9 | 15,7 | 776 | 41,9 / 70,7 / 28,5 (+38,9) | 65,4 | 777 526 | certa |
| `e2-1-state` | 33,1 → 46,1–76,1 | 38,8 / 39,3 / 43,5 | 21,6 | 677 | 41,7 / 67,7 / 28,2 (+36,7) | 64,6 | 892 138 | certa |
| `e2-1-state` | 33,6 → 48,4–78,4 | 39,6 / 40,4 / 43,6 | 21,3 | 860 | 41,6 / 65,8 / 28,1 (+34,6) | 63,9 | 872 867 | certa |
| `e2-1` | 33,3 → 48,1–78,1 | 39,0 / 39,5 / 43,5 | 21,9 | 699 | 42,9 / 67,1 / 28,2 (+36,5) | 64,0 | 926 483 | certa |
| `e2-1` | 33,3 → 47,9–77,9 | 38,9 / 39,5 / 43,3 | 22,1 | 712 | 42,4 / 66,6 / 28,4 (+36,2) | 64,1 | 941 782 | certa |

- **Ruído no FE (mesmo braço, duas partidas):** quadro médio 1,7 ms no `off` (o `off` da rodada 2 teve um trecho a
  ~43 ms de +25 a +29 s da chegada; `1% low` 15,7), 0,8 ms no `e2-1-state` e 0,1 ms no `e2-1`. Médias por braço:
  40,1 / 39,2 / 39,0 ms. O `>40 ms/min` acompanha a mediana colada em 40 ms e muda centenas por partida.
- **`OnCPUWrite`:** ~63 000 a 65 000/s no FE, igual nos três braços. A espera fica em 778 a 826 ms/s no `off`, 873 a
  892 no `e2-1-state` e 926 a 942 no `e2-1`, a mesma ordem nas duas rodadas. No Ocarina, 110 / 113 / 148 ms/s, em uma
  partida. `prepare draw` por draw no FE: 91 a 95 us (`off`), 104 a 109 (`e2-1-state`), 111 a 112 (`e2-1`).
- **Conferências pedidas (verificado nos logs):** `[E2DrawPath]` sai uma vez em cada braço com a sonda, com o modo
  certo, e não sai no `off`. Na linha `Render thread` dos braços com a sonda, `full compares for a bind outside the
  mask` fica em 0/s em todos os relatórios das janelas; `relocked` em 0/s no `e2-1`; `E waited for R holding a cache
  lock` em 0 em todos os braços. `draws under one buffer lock` é igual aos `topology-only packets` no `e2-1`.
- **Imagem:** a olho, no `step-09` (Ocarina) e no `step-01` da cena (FE), igual entre os braços de cada jogo.
- **O FE mudou de patamar entre 06:59 e 07:10 (medido; causa não achada):** os braços da 1ª tentativa (06:51 a 06:59,
  descartados por janela desigual) rodaram a 36,8 (`e2-1-state`), 37,5 (`e2-1`) e 37,0 ms (`off`, janela 41 s depois
  da chegada). Tudo desde 07:10 roda a 38,8 a 40,9 ms, inclusive um `e2-1` com a janela 42 s depois da chegada (39,0).
  Não é o ponto da cena: em todas as partidas a mediana a cada 4 s fica plana de ~13 s depois da chegada até o
  `quit`, dentro de ~1 ms. As linhas `Threads:` (front, back, render, game, em % da janela) são as mesmas nos dois
  lotes com o quadro ~2,5 ms mais longo; todas as threads mais lentas na mesma proporção sugerem a máquina (clock,
  temperatura ou processo de fundo), não o emulador (hipótese; sem medida de clock). Entre os dois lotes só houve
  edição de arquivos e leitura de logs, nada rodando.
- **Ressalvas:** Ocarina com uma partida por braço (sem ruído medido). Partidas descartadas no FE: duas do `off` com a
  janela na tela de dica do carregamento e uma do `e2-1` com a janela 42 s depois da chegada (`debug-server.md` 4.9).
- **Não rodou:** a suíte `tests.exe` (fora do pedido desta rodada); o Bananza e o Pokopia (o pedido cita só Ocarina e
  FE).

### 10.40 Pré-revisão do planejador sobre `10.37` e `10.38`, com a leitura de `10.39` (planejador, 2026-11-27; sobre `38ce8ac`)

Veredito: os três desenhos do Neon seguem para o código com as decisões abaixo (conferidas no código; o que não diz
grau é hipótese).

- **Leitura de `10.39` (E2-1):** sem ganho demonstrado (Ocarina dentro de uma partida; FE 40,1 / 39,2 / 39,0 ms com
  ruído de 1,7 ms) e a espera de `OnCPUWrite` sobe nos dois braços com a sonda (FE 778–826 → 873–942 ms/s). E2-1 fica
  desligado; não se apaga agora porque o imposto que ele corta está escondido atrás do empréstimo por `samples_budget`
  (`10.37.1`): mede-se **E2-2 sozinho e E2-2 com `e2-1-state`** na próxima rodada; se E2-1 não somar, sai então.
- **E2-2 em política própria:** `e2_samples_budget=off|e2-2a|e2-2` (padrão `off`; `e2-2` = `e2-2a` + `e2-2b`), não
  dentro de `e2_draw_path`, para medir sem confundir com E2-1 (`roles/planner.md` 2: uma política por experimento).
- **[B] em `E2-2a` (crash alcançável):** E decide pelo `zpass_pixel_count_enable` da sua vista; R não pode decidir de
  novo pela dele. Se divergirem, R chama `StartCounter` sem `PrepareCounter` e `Ledger::Begin` lança `logic_error`
  com a cauda cheia (`sample_segments.h:107–109`). A decisão vai no slot do draw (e do clear), R pula o
  `PrepareCounter` só pelo bit, e a divergência entre o bit e o registro que o `CounterEnable` lê é contada e logada.
  Os caminhos síncronos (`vk_rasterizer.cpp:1446`, `:3036`, `:3106`) não mudam.
- **`E2-2b`:** aceito como desenho; a prova de `10.37.2` é hipótese até o caso adversarial do harness (R atrasado,
  selo depois da volta do orçamento) e os mutantes passarem. `samples_drains_in_posted_packet` e `SealCause::Other`
  seguem erro duro. Classe contrato: codador Opus, sozinho.
- **D1 (`10.37.3`):** aceito. Item 2 (descartar o pouso `early` sobre escrita segurada, inteiro; pular a interseção no
  não `early`) é a correção e vai sem política, com a consulta ao registro sempre ligada. Conferido: o descarte deixa
  os bytes `gpu_modified`, então a leitura que viria do pouso (`ReadTrapFlushArea`, `buffer_cache.h:832`) cai na
  operação de sincronia, que chama `InvalidateGPUCache` antes (`gpu.cpp:487`). Item 1 (`InvalidateGPUCache` por quadro
  no `TickFrame`) muda custo, não exatidão: commit separado. **Resíduo declarado [D]:** `ForEachHeld` não vê o que um
  `Gather` já tirou e ainda não aplicou (`gpu_dirty_memory_manager.h:210–214`); um pouso de `ReadTrapFlushArea` (thread
  do convidado) nessa janela ainda sobrescreve. Sem caso medido; o contador novo de descartes não o vê.
- **E1 (`10.38`):** aceito. A pré-passagem `RequestReleases` e o portão por entrada em `Remap`/`NativeRemap` ficam
  (defesa em profundidade, comentário atualizado), sem remoção neste lote.
- **Despacho:** E1 e D1 em paralelo (arquivos disjuntos), depois E2-2 sozinho; pré-revisão do planejador em cada
  entrega e o revisor final no lote.
- **Leitura das entregas (planejador):** E1 (`10.41`) aprovado na pré-revisão, fiel a `10.38`; o `wait` do passo 1 só
  acorda na transição `1 → 0`, que sempre notifica (`session_lifecycle.h`, `LeaveMapRequest`), e o guarda vem antes do
  `mutex` do dispositivo; os desvios de `10.41` ficam. D1 (`10.42`) aprovado com um delta de custo (`SplitByHeld`
  era O(n²) nas faixas seguradas por pouso; agora `MergeHeld` ordena e funde uma vez, `a0d9eb4`). Conferido no branch
  juntado: `policy-harness` 113 casos nas 6 execuções. O custo do D1 (consulta sempre ligada e `InvalidateGPUCache`
  por quadro) não foi medido: a linha `Read back` da próxima rodada diz.

### 10.41 Relato: barreira em dois passos para pedidos de mapa e remapeamento (E1-A-B2, 10.38) (codador, 2026-11-27; `dfa2d56..6c6f849`)

```text
Item: E1 Parte A, E1-A-B2, fecho de 10.36 pelo desenho 10.38 com as decisões de 10.40. Commits: `dfa2d56..6c6f849` (4 commits de código e ferramenta; o 5º é este relato). Relato: `critical-path-study.md` 10.41.
Harnesses: frame-stats-harness: 557 casos / 1346815 asserções nos três builds (-O2, TSan, ASan+UBSan; 3 casos novos `[session-lifecycle]`, 37 na tag, o decisivo em `Remap` e `NativeRemap`).
Mutações: `session-lifecycle-mutants.py` 106 de 106 derrubadas por asserção (bateria inteira: o `Begin`/`Reset`/fim da janela mudaram; 7 novas); controle 0 de 37; controles do executor 11 de 11.
msvc-check: 3 arquivos, 2 verificados, 0 parciais, 0 não verificados, 1 falha (`nvhost_as_gpu.cpp`: o clang cai como na base, 10.35), 0 achados; `g++ -fsyntax-only -Wall -Wextra -Wshadow -Wconversion` com o fmt 12 da pasta do `msvc-check`: 0 erros e nenhum aviso nas linhas tocadas.
Não compilou na nuvem: `nvhost_as_gpu.cpp` (só `g++ -fsyntax-only`).
Só o Windows confirma: `refused_remaps=` na linha `[SessionLifecycle]` (esperado 0 num fechamento sem pedido de mapa na janela); havendo recusa, `GPU VA map request refused during the shutdown`; nenhum fechamento preso na Fase 1 (a espera por pedido em voo não deve passar de uma ioctl).
Custo esperado: nenhum caminho por draw tocado. Cada um dos 5 pedidos faz um `fetch_add` e um `load` seq_cst e, ao sair, um `fetch_sub` seq_cst (mais um `load` no `1 → 0`); só em ioctl de mapa. Não medido.
Lacunas locais decididas: nomes `MapRequestGuard`, `MapRequestsInFlight`, `IsBlockingMapRequests`; instância `SessionLifecycle::Current()` (o desenho dizia `Global()`, que não existe); aviso `GPU VA map request`.
Parei por: fim da entrega.
```

- **Sem reentrada do guarda (verificado por leitura):** nenhum dos 5 corpos chama outro dos 5 nem a si mesmo (`AllocateSpace` `nvhost_as_gpu.cpp:346–462`, `ModifyKind` `:541–573`, `NativeRemap` `:574–658`, `Remap` `:659–727`, `MapBufferEx` `:728–820`, antes da edição; só chamam `RefusesRemap`, `Map`, `MapSparse`, `PinHandle`). `MapNative4K`, `ReserveNativeSparse4K`, `MapNativeImage`, `GetNativeSyncpointShim` e `ModifyNativeKind` chamam um deles de cada vez, em sequência, sem guarda própria: cada chamada toma e solta o seu.
- **Sem deadlock (verificado por leitura):** `BeginUnmapDeferral` é a primeira instrução da Fase 1 (`core.cpp:525`, dentro do lambda de `ShutdownMainProcess`); antes dela não há trava de dispositivo ou serviço, e `suspend_guard` só é tomado em `core.cpp:556`, depois. Os guardas são tomados antes do `mutex` do dispositivo e soltos depois dele (destrutor de variável local declarada antes do `scoped_lock`), então a espera do passo 1 só depende de pedidos que já correm sem esperar pela Fase 1.
- **Desvios do desenho:** (1) `Reset()` também zera `defer_unmaps` e `in_flight_map_requests` (o desenho dizia `block_map_requests` e o contador; `defer_unmaps` não era zerado antes e fica coerente com o resto); (2) o ramo de violação de `Shutdown` ("janela ainda ligada depois da Fase 4") também zera `block_map_requests`, senão uma janela encerrada à força deixaria a barreira fechada para a próxima sessão (caso (b) abaixo); (3) pré-passagem e portão por entrada mantidos (10.40), só os comentários mudaram.
- **Testes (modelos, com `SessionLifecycle` e a fila reais; `Remap` e `NativeRemap` modelados como em 10.35, com um ponto de parada depois da validação):** (a) guarda: contado em voo enquanto vive, movido sem contar duas vezes, desengajado na janela e sem deixar contagem, `EndUnmapDeferral` e `Reset` reabrem o portão; (b) janela deixada aberta depois da Fase 4: violação contada, as duas chaves desligadas; (c) o caso de 10.38 item 3, em threads reais: A entra, valida o lote que libera e remapeia a mesma faixa e para; B inicia o fechamento e fica bloqueado com `IsDeferringUnmaps() == false`; C recebe `Busy` (`refused_remaps == 1`, sem pino, sem retido, registros iguais); A aplica o lote inteiro com sucesso, registro igual à GPU; só então B abre a janela.
- **Mutação (temporária, desfeita, resultado dito):** `map-barrier-no-wait` e `map-barrier-window-first` derrubam (c) (A aplica com a janela aberta: liberação retida, mapa recusado, `Refused`); `map-enter-ignores-block` derruba (a) e (c); `map-end-keeps-block` derruba (a) e (c); `map-leave-no-notify` derruba (c) (B não acorda; a asserção de fim falha depois de 5 s); `map-refused-keeps-count` derruba (a) e (c); `map-shutdown-keeps-block` derruba (b). Sem mutante para a limpeza em `Reset()`: é redundante com o ramo de violação e com `EndUnmapDeferral`, e nenhum estado público leva `block_map_requests` ligado até um `Reset` (hipótese: equivalente).
- **Tentado e não serviu:** o primeiro `map-barrier-no-wait` (tirar só o `wait`) sobreviveu: o laço virava espera ocupada e continuava certo; o mutante agora zera a leitura inicial do contador. O gancho de parada do modelo disparava para o pedido C do mutante `map-enter-ignores-block` (`promise` com dois valores, exceção): agora só o primeiro pedido para.
- **Resíduo declarado [D]:** `FreeSpace`, `UnmapBuffer` e `UnmapNative4K` não entram na barreira (são o lado do desmapeamento, já cobertos por `EnterUnmapBody`); um pedido de mapa aceito antes do fechamento atrasa o início da Fase 1 pelo tempo de uma ioctl (sem medida).
- **Não reproduzido nem medido:** nada roda o fechamento nem o `nvhost_as_gpu` real na nuvem.

### 10.42 Relato: D1, o pouso `early` sobre escrita segurada e o `InvalidateGPUCache` por quadro (codador, 2026-11-27; sobre `dfa2d56`)

```text
Item: D1 (`10.37.3`, com `10.40`). Commits: `8457f33` (correção, sem política), `e2c8c6e` (`InvalidateGPUCache` por quadro no `TickFrame`) e o commit de ferramentas e docs que fecha este relato. Branch `coder/d1-early-over-held`, sem push. Relato: `critical-path-study.md` 10.42.
Harnesses: policy-harness (onde estão os casos de `read_downloads`; o `frame-stats-harness` não cobre este código): 114 casos nas duas builds (-O2, ASan+UBSan), três ordens cada, 5 casos novos `[policy-pure]` em `src/tests/video_core/read_downloads.cpp`; as seleções de 1 caso passaram; back-stats-harness: 48 casos / 1278 asserções nas duas builds; `stats_sites.py --check`: 120 sítios, 0 problemas. TSan não rodou (nenhuma thread no código novo; o `LandGuarded` é puro).
Mutações: 7 de 7 derrubadas por asserção (`rdl-d1-early-ignores-held`, `-early-lands-anyway`, `-held-written`, `-drop-bytes-zero`, `-held-offset`, `-held-skips-clean`, `-early-always-dropped`); controle sem mutação: 0 de 114; controles do executor passaram.
msvc-check: `sh tools/msvc-check/run.sh dfa2d56`, 0 achados (ver a linha final no log de validação).
Não compilou na nuvem: `buffer_cache.h` (templates; só o `msvc-check` e o `LandGuarded` puro no teste), `vk_rasterizer.cpp`, `back_thread_stats.cpp` (a tabela do relatório roda no back-stats-harness).
Só o Windows confirma: `landings over held CPU writes` em 0 (`medio`); `early copies dropped over held CPU writes N (B bytes)` na linha `Read back early`; imagem certa no Ocarina e no FE.
Custo esperado: por pouso (23 a 145/s), a consulta ao registro (4 guardas sem disputa) que antes só rodava com `medio`, mais uma passagem sobre as faixas da entrada só quando `early` e há faixa segurada; por quadro, um `InvalidateGPUCache` (um `Gather` por gerenciador; a aplicação só se houver escrita segurada). Não medido.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Decisão pura num header leve (`read_downloads.h`, `LandGuarded` e `SplitByHeld`):** o `LandReadDownload` real não compila na nuvem, então a regra (descartar a entrada `early` inteira com qualquer byte segurado; senão pousar tudo menos a interseção) está fora dele e é a que o teste exercita; o `buffer_cache.h` só passa as faixas de `ForEachHeld` e os efeitos (`WriteBlockUnsafe`, `gpu_modified_ranges.Subtract`, `early_landed.Add`).
- **(a) Conferido (verificado por leitura):** a entrada pousada sai de `read_downloads` antes do pouso (`read_downloads.h` `Queue::PopUpTo` move e tira da fila; no caso `Push` recusado, `buffer_cache.h` `RecordReadDownload` nunca a enfileirou); o descarte não chama `clean`, então `gpu_modified_ranges` não perde nada nem `early_landed` ganha, e `ForEachFresh`/`NewestOver` não veem a entrada (teste "a dropped entry leaves no fresh bytes"). A leitura seguinte em `ReadTrapFlushArea` pergunta `IsRegionGpuModified` depois do pouso (`read_traps.h` `ReadArea`): os bytes seguem modificados, a área sai não `preemtive` e a leitura passa pela operação de sincronia, que chama `InvalidateGPUCache` antes (`gpu.cpp:487`, citado em `10.40`; não reaberto). O contador `served landed now` conta `modified_before_landing` e pode contar uma leitura cujo pouso foi descartado (só estatística).
- **(b) Quem chama `LandReadDownload` (verificado por leitura):** todas sob `buffer_cache.mutex`: `TickFrame` do cache (`LandDoneReadDownloads`, dentro do bloco do `RasterizerVulkan::TickFrame`), `ReadTrapFlushArea` (`vk_rasterizer.cpp` `GetFlushArea` toma o mutex e chama `ReadTrapFlushArea`, na thread do convidado), `DownloadMemoryForRead` (`LandDoneReadDownloads`, na operação de sincronia, mutex tomado em `FlushRegionForRead`), `FinishRead` (thread do convidado, mutex tomado, depois da espera sem trava) e `CheckEarlyLanded`. `ForEachHeld` toma a `guard` de cada gerenciador, que é folha: nenhum `Gather` roda callback sob ela e nada sob ela toma `buffer_cache.mutex`; antes isso já rodava sob o mutex com `medio`, agora sempre.
- **`InvalidateGPUCache` no `TickFrame` (`e2c8c6e`):** no ponto da chamada nenhuma trava de cache está tomada (o escopo do `texture_cache.mutex` fecha antes; o do `buffer_cache.mutex` abre depois), e `OnCachedWrites` toma as duas (verificado por leitura). `TickFrame` é chamado do fim do `Composite` do `RendererVulkan`, na mesma thread que roda a operação de sincronia e os `InvalidateGPUCache` adiados do `SubmitList` (hipótese: dois `Gather` ao mesmo tempo no mesmo gerenciador é a corrida declarada em `gpu_dirty_memory_manager.h` `GatherT`, que não existe se as três chamadas são da mesma thread; não conferi o agendamento em todos os modos).
- **Desvio do desenho:** (1) o relato usa o `policy-harness`, não o `frame-stats-harness`, porque os casos de `read_downloads` moram lá; (2) o não `early` agora também **conta e loga sempre** `read_back_landed_over_held` (antes só com `medio`), com texto novo do aviso (`skipped ... the guest's newer bytes there were kept`); (3) o descarte conta sempre `read_early_dropped_over_held` e seus bytes (`AGENTS.md` 5.1), mesmo sem `medio`, na linha `Read back early` (só impressa com `medio`); (4) no não `early` os bytes segurados saem da escrita mas **continuam saindo de `gpu_modified_ranges`** (`clean` como antes): a escrita segurada, ao ser aplicada, faz `OnCPUWrite` sobre a mesma faixa.
- **Resíduo declarado (`10.40`):** o que um `Gather` já tirou e o cache ainda não aplicou não aparece em `ForEachHeld`; um pouso da thread do convidado nessa janela ainda sobrescreve. O contador de descartes não o vê. Comentado no código.
- **Testes (puros, `LandGuarded` real):** (a) `early` com um byte segurado: nada escrito nem limpo, `dropped_bytes` e `over_held` certos; (b) `early` com faixas seguradas encostando nas bordas mas sem sobrepor, e sem faixa: pousa como `Land`; (c) não `early`: duas faixas seguradas sobrepostas e fora de ordem mais uma na borda da segunda cópia: escreve o resto com os `offset` certos, `over_held` conta cada byte uma vez, `clean` inteiro; (d) sem faixa, igual a `Land`; (e) entrada descartada não deixa `ForEachFresh` nem `NewestOver`. Mutações: `early-ignores-held` e `early-lands-anyway` derrubam (a) e (e); `early-always-dropped`, (b); `held-written` e `held-offset`, (c); `drop-bytes-zero`, (a); `held-skips-clean`, (b), (c) e (d).
- **Não reproduzido nem medido:** o efeito em jogo (`landings over held CPU writes` → 0) e o custo por pouso e por quadro.
- **Delta da pré-revisão (custo, sem mudar resultado):** as faixas seguradas são ordenadas e fundidas uma vez por pouso (`read_downloads.h` `MergeHeld`, tocando e sobrepondo), e `SplitByHeld` faz uma busca binária e uma varredura sobre a lista fundida, em vez de O(peças × faixas) com crescimento O(faixas²); as `copies` não vêm em ordem de endereço, por isso a busca binária por peça. Caso novo com faixas fora de ordem, sobrepostas, contidas e encostadas (policy 115 casos nas duas builds; 113 na lista pura); mutantes `merge-unsorted`, `merge-not-touching` e `merge-shrinks` derrubados (10 de 10 `rdl-d1-*`, controle 0 de 115). Custo: uma alocação por pouso com faixa segurada (nenhuma sem faixa). Não medido.

### 10.43 Parecer do delta de E1-A-B2 sobre `3243f6a6` (revisor, 2026-11-27)

**Veredito:** aprovado. [B] abertos: nenhum.

- Fechado o bloqueio de 10.36. Quem já foi admitido termina o lote inteiro sob a mesma regra. O fechamento espera com
  os consumidores da GPU ainda ativos, e um pedido novo recebe recusa antes de alterar o estado. Conferido pela ordem
  do fechamento, pelo escopo da proteção nos dois remapeamentos e pelo teste concorrente relatado em 10.41.

**Rodou:** só leitura. **Não rodou:** fechamento no Windows. A conferência segue nos logs das partidas normais.

### 10.44 Parecer do diff de D1 sobre `a0d9eb46` (revisor, 2026-11-27)

**Veredito:** bloqueado para fechamento. [B] abertos: D1-B1.

- **[B] D1-B1. A validação pode aprovar perda de dados.** A métrica antiga contava cópias que passaram por cima
  de escritas do jogo. A linha com o mesmo nome agora conta apenas as interseções puladas em leituras sob demanda.
  As cópias adiantadas têm um contador de descartes próprio. Na sonda, uma cópia adiantada preservou os quatro bytes
  quando a escrita ainda aparecia na consulta. Quando a escrita já havia sido recolhida para aplicar ou chegou
  após a consulta, a cópia substituiu os quatro bytes mais novos, limpou o registro de alteração e devolveu zero
  interseções e zero descartes. Esse zero pode passar pelo critério de Windows e liberar E5 sem verificar D1.
  Fecha quando a proteção ou a validação distingue esses casos de um pouso íntegro. Para fechar D1 por medição,
  mostrar cobertura nas duas janelas e integridade dos dados em Ocarina e FE. Até lá, o descarte é mitigação parcial.
- **[D] D1-D1. Isolar o custo da aplicação por quadro.** Ela foi adicionada a todo quadro Vulkan apresentado, inclusive
  nos modos sem cópia adiantada. Com escritas pendentes, pode acrescentar espera pela renderização e disputa pelos
  caches. O inventário 7.8 também deixa em aberto quem pode executar o fim do quadro: uma execução fora da thread
  habitual agora pode recolher escritas em paralelo. Alternativa: medir a proteção sozinha e a aplicação por quadro em
  braços separados, mantendo esta última na thread que já aplica as escritas. Comparar cauda do quadro, espera da
  GPUBack pela GPURender e custo das leituras nas mesmas cenas, incluindo o trabalho perdido em cópias descartadas.

**Rodou:** sonda C++ otimizada, três casos, com o gerenciador de escritas e a lógica de cópia reais. A ordem e a memória
do jogo foram modeladas. **Não rodou:** renderizador Vulkan nem Windows. A sonda verifica o ponto cego e o efeito nos
bytes, sem estimar frequência em jogo nem custo por quadro.

### 10.45 Relato: E2-2 como experimento `e2_samples_budget` (codador, 2026-11-27; `daf9035..`)

```text
Item: E2-2 (10.37.2, com as decisões de 10.40), experimento atrás de `e2_samples_budget=off|e2-2a|e2-2`, padrão `off`, independente de `e2_draw_path` (`AGENTS.md` 4.1). Commits: `daf9035..` (5 commits: `0394e6d` política, `5d71b78` E2-2a, `77a784f` E2-2b, `5c387da` contadores e texto do log, e este relato). Branch `coder/e2-2-samples-budget`, sem push. Relato: `critical-path-study.md` 10.45.
Harnesses: frame-stats-harness: 567 casos / 6010490 asserções nos três builds (-O2, TSan, ASan+UBSan; 10 casos novos `[e2-samples-budget]`); policy-harness: 114 casos / 1849 asserções (seis execuções; 1 caso novo) e as seleções de 1 caso; back-stats-harness: 48 casos / 1278 asserções (seis execuções); `stats_sites.py --check`: 120 sítios, 0 problemas.
Mutações: `e2-samples-budget-mutants.py` 26 de 26 derrubadas por asserção (9 em `e2_samples_budget.h`, 17 no orçamento de `render_view.h`; controle 0 de 10; controles do executor 11 de 11); `policy-harness/mutants.py` por nome, 12 de 12 (`e2sb-*` e `e2-*`; controle 0 de 116).
msvc-check: `sh tools/msvc-check/run.sh daf9035`: 10 arquivos, 10 verificados, 0 parciais, 0 não verificados, 0 falhas; 0 achados.
Não compilou na nuvem: `vk_rasterizer.cpp`, `vk_query_cache.cpp` (só `msvc-check`, inteiros); `back_thread_stats.cpp` pelo back-stats-harness.
Só o Windows confirma: o A/B (`windows-pending.md`, três braços); `[E2SamplesBudget]` uma vez no log; `zpass bit against R's register` em 0; `samples drains in a posted packet` e `other` em 0 com `e2-2`; imagem (oclusão) certa.
Custo esperado com `off`: por draw ou clear postado, o `ChargesSamples` (constante com `off`) e um bool gravado no slot; em R, por draw e clear postados, o `PreparesZpass` (dois testes); por reserva do orçamento, um teste de `recharge` antes de cada `TryReserveStep` e `TryReserveQuery`; por relatório de estatística, uma leitura relaxada de `seals_paid`. Não medido.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Previsto (hipótese, pelas faixas de 10.37.1 e 10.37.2; `10.24`, `226a9cf`):** FE com `e2-2`: `samples_budget_refused` `267/s → perto de 0` (quase todo draw do FE tem `zpass` desligado: `110/s` reports e `1/s` pacote de 256 passos), `lend draw` `252–293/s → ~27/s` (só `handle table GPU-modified`), `E waited for R` `lend draw + parked` `68,6–69,1 → ≤ 20 ms/s`. Ocarina: `samples_budget_refused` `2.016–2.033/s → < 100/s`, `CatchUpRender(Query)` `1.635–1.724/s` e `LendDraw` `845–951/s` caem a uma fração, `E waited for R` `query` + `lend` (`35–47 ms/s`) `→ ≤ 10 ms/s`; pacotes pagos por cauda de passos perto dos `414 + 65/s` selos de 256 passos e de reset que `10.24` mediu em E. **O que derruba:** `samples drains in a posted packet` > 0, `other` > 0, `zpass bit against R's register` > 0, erro de oclusão ou de imagem, ou `E waited for R` caindo menos de 30 ms/s nos dois jogos (`10.37.2`).
- **As três conferências de antes do E2-2b (verificado por leitura, `docs/roles/planner.md` 2):** (1) `Checkpoint` (`vk_query_cache.cpp:541–590`) com `!diagnose_values`: `ledger.Seal` (`:542`; `Retire` só lê atômicos), `NoteUnbudgetedMutation`, `scheduler.RequestOutsideRenderPassOperationContext` e `Record` (`:546–561`), `reducer->Run` (`:564`; `vk_compute_pass.cpp:483–520`: `queue.Acquire` e `scheduler`), `pending_sync`/`pending_flush` (`:588–589`); o `staging_pool.Request` só no ramo `diagnose_values` (`:567–585`); nenhuma trava de cache, nenhum `Drain` nem `Finish`. O `Prepare` (`sample_segments.h:426–435`) só drena com `InFlight() == MaxPackets` (`:428`, `:432`); o `Drain` + `Finish` do caminho de bancos do `PrepareCounter` (`vk_query_cache.cpp:296–305`) segue guardado por `bank_slots`, que a recarga não toca. (2) `compute_pass_descriptor_queue`: os passes do cache de buffers (`vk_buffer_cache.cpp:1148–1166`) só correm em E num draw que E empresta antes da metade (`vk_rasterizer.cpp:1948–1954`, PD2-E4-B1, que já diz que a fila é de R); os do cache de texturas (`vk_texture_cache.cpp:2094`, `:2113`, `:3575`) correm no lado de textura (R, no `PlayDraw`, sob `texture_cache.mutex`) ou em E depois de alcançar R; o `Resolve` condicional (`vk_query_cache.cpp:1569`) só pelo caminho lento do ACR, que alcança R antes (`vk_rasterizer.cpp:4793`); o `TickFrame` de E alcança R antes do `compute_pass_descriptor_queue.TickFrame` (`vk_rasterizer.cpp:4714–4719`); todo `Record` de E passa pelo `GateOnEngine` (`vk_rasterizer.cpp:1726`, instalado em `:956`), que espera R. Nenhum uso de E em paralelo achado. (3) O selo em R já existe: `CheckpointFor(Cross)` (`vk_query_cache.cpp:391`) chama o mesmo `Checkpoint` que `Slices` (`:288`), `Reset` (`:352`) e `Full` (`:391`); o E2-2b muda a frequência, não o caminho.
- **A prova de 10.37.2 (era hipótese; medida no modelo):** o caso adversarial (40 sementes × 20.000 operações, o `Ledger` real, R atrasado e tocando só parte do que recebeu, nada aposentado entre refreshes) confere, a cada operação tocada, `selos em R desde o refresh ≤ pacotes pagos quando ela foi aceita`, `InFlight < MaxPackets` e 0 drenos: passou. Nas 40 sementes: 1.213 pacotes pagos por cauda de passos e 898 por cauda de relatórios; selos em R: 73 `slices`, 276 `full`, 6 `reset`, 0 `other`. Recusas (alcances de R) nas mesmas sementes: 221 com a recarga, 48.813 sem ela (`e2-2a`). O caso determinístico: com 6 passos livres, o orçamento paga no 6º draw e no 261º; R sela no 7º e no 263º.
- **Desvios do desenho e lacunas decididas:** (1) a recarga de relatórios não pede `bank_slots > Margin` (um relatório não toma slot de banco); a de passos pede, como o desenho. (2) Um relatório que precisa da recarga e também pode cruzar paga dois pacotes (a recarga e o cruzamento), conservador; o `Ledger` só sela uma vez nesse caso. (3) A decisão de R está em `RasterizerVulkan::PreparesZpass`: pelo bit; o registro só acrescenta o `PrepareCounter` quando diverge para "ligado" (10.40). A divergência conta com a política ligada (com `off` o bit é sempre 1). (4) O clear postado leva o bit em `ClearOn(..., std::optional<bool>)`; o caminho síncrono passa vazio e prepara sempre. (5) `seals_paid` é um atômico do processo (`e2_samples_budget.h`), gravado uma vez pelo construtor do rasterizador; o alarme de `CheckpointFor` e a linha leem dele. (6) Com `e2-2`, o trecho de selos da linha `Render thread` diz `paid by e2_samples_budget: full, slices, reset` e só `other` como "must be 0". (7) Os contadores de draws e clears não cobrados só contam com as estatísticas ligadas (um `fetch_add` por draw no FE seria ~100 mil/s).
- **O que ficou sem trava e por quê (experimento):** o bit é escrito por E no slot antes do `Post` e lido por R depois de pegar o pacote, a mesma publicação dos outros campos do slot. `seals_paid` é escrito antes do primeiro pacote; leituras relaxadas.
- **Verificação parcial declarada:** a última bateria do orçamento (17) e o `frame-stats-harness` rodaram antes de um caso do E2-2a trocar `REQUIRE_NOTHROW` por `try` e `REQUIRE_FALSE` (o executor conta exceção como erro, não como morte); o caso mudado passou no -O2 e a bateria da política (9) rodou depois.
- **Testes (puros, os headers reais e o `Ledger` real):** decisão de E e de R; draws e clears com `zpass` desligado não tomam passo nem slot (com `off`, tomam até o limite); a divergência no limite: pelo bit com o acréscimo do registro, prepara e sela; sem preparar, `Ledger::Begin` lança (o [B] de 10.40); o caso adversarial; o determinístico de passos e de relatórios; recarga com folga estrita, recusa sem pagar na falta de pacote ou de slot, reset e relatório pagos guardando relatórios, regiões e `tail_has_report`; `diagnose_values` e os modos sem `e2-2` recusam no limite como antes; `SealOnRenderIsDefect` e o trecho de selos. O caso L4-1 de `render_view.cpp` segue com o orçamento padrão (sem recarga) e as invariantes de antes (o `off` intacto).
- **Achado de passagem:** em `render-view-mutants.py`, os padrões de `l41-seal-line-reset-as-slices` e `sd-step-keeps-zeroing` foram ajustados para seguir únicos; 10 outros padrões do script já não casavam (0 ou 3 vezes) antes desta entrega (`block-bytes-kept`, `l41-seal-cross-is-defect`, `acr-segment-*`, entre outros) e não foram mexidos.
- **Não reproduzido nem medido:** ganho, imagem e espera dependem do Windows.

### 10.46 Leitura dos pareceres 10.43 e 10.44 e pedido de delta do D1 (planejador, 2026-11-27; sobre `4f7f4dd`)

O rótulo 10.45 fica com o relato do E2-2 (codador, em curso).

- **E1 (10.43):** aprovado. Fica só a conferência nos logs das partidas normais (`windows-pending.md`).
- **D1-B1 (10.44): mantido como [B]**, sem rebaixamento (`roles/planner.md` 4): o pouso pode sobrescrever bytes novos
  do convidado com o contador em zero, o que fere `AGENTS.md` 5.1 e deixa o critério do Windows cego. Retiro o
  "resíduo declarado [D]" de 10.40: o revisor mostrou na sonda as duas janelas (escrita já recolhida pelo `Gather` e
  ainda não aplicada; escrita que chega depois da consulta). O código de 10.42 fica no `dev`: não piora nada e cobre o
  caso visível; até o delta é **mitigação parcial declarada**, e E5 não promove.
- **Delta pedido ao Neon (um delta, `roles/planner.md` 2):** fechar ou contar as duas janelas. Direção do planejador,
  a confirmar no desenho: (1) entrada `early` é opcional (descartada, a leitura cai na operação de sincronia), então
  basta saber se há `Gather` tirado e não aplicado, por exemplo um contador de aplicação pendente que o `Gather` sobe e
  a aplicação nos caches desce; pendente ≠ 0 descarta a entrada, com causa própria no contador; (2) a escrita que chega
  depois da consulta não se impede sem parar os núcleos (a mesma corrida de qualquer flush contra escrita da CPU): conta-se
  por checagem depois do pouso (`GatherEpoch` mudou ou `ForEachHeld` cruza o que foi escrito); (3) critério novo do
  Windows: os contadores das duas janelas mais a comparação de bytes de `native_read_back=trap-early-check` no Ocarina
  e no FE.
- **D1-D1 (10.44): aceito.** A aplicação por quadro de `606a4c9` passa a agir só com cópia adiantada e ganha chave
  temporária (`AGENTS.md` 5.7) para os dois braços que o revisor pede (proteção sozinha; proteção mais aplicação por
  quadro). O delta diz em que thread roda o `TickFrame` hoje e se alguma fora da habitual pode chegar lá (inventário 7.8).
- **Leitura do E2-2 (10.45):** aprovado na pré-revisão. A recarga só age com `e2-2` e sem `diagnose_values`
  (`e2_samples_budget.h`, `Recharges`); a de passos exige folga de pacote e de slot de banco, como 10.37.2. R decide
  pelo bit do slot; na divergência para "ligado" prepara mesmo assim e conta (troca a queda de `Ledger::Begin` por um
  possível dreno contado: aceito para o experimento). Os desvios de 10.45 ficam. Sai do `dev` direto ao A/B
  (`handoff-tester.md` 1) e ao revisor; promover pede o A/B com ganho e o parecer.

### 10.47 Delta de desenho do D1 (fecha `D1-B1` e `D1-D1` de `10.44` conforme `10.46`) (Neon, 2026-11-27; sobre `997ca02`)

Fecha as duas janelas de `D1-B1` e a questão de thread/custo de `D1-D1` numa única rodada, mantendo `LandGuarded` puro e testável no `policy-harness`:

1. **Janela 1 de `D1-B1` (escrita já recolhida pelo `Gather` e ainda não aplicada aos caches) — fechamento exato:**
   - Em `Core::DirtyGuardRegistry` (`src/core/gpu_dirty_memory_manager.h:415–445`), acrescentar `std::atomic<std::uint32_t> pending_applies_{0}` com RAII `GatherApplyGuard BeginGatherApply() noexcept` (`fetch_add(1, seq_cst)` na entrada; `fetch_sub(1, release)` no destrutor) e `[[nodiscard]] std::uint32_t PendingApplies() const noexcept` (`load(seq_cst)`).
   - Em `Core::GPUDirtyMemoryManager` (`gpu_dirty_memory_manager.h:203–261`): subir `gather_epoch` para `fetch_add(1, release)` em `GatherT` e `load(acquire)` em `GatherEpoch()`.
   - Em `GPU::Impl::InvalidateGPUCache()` (`src/video_core/gpu.cpp:204–276`): abrir `const auto apply_guard = Core::SessionDirtyGuardRegistry().BeginGatherApply();` **antes** de `GatherAll` / `GatherGPUDirtyMemory` (`:227`, `:232`); o guarda só sai **depois** de `renderer->ReadRasterizer()->OnCachedWrites(cached_writes)` (`:270`, `:275`) retornar (ou no retorno antecipado quando `cached_writes.empty()`).
   - **Prova de cobertura (zero ponto cego na Janela 1):** em `BufferCache::LandReadDownload()` (`buffer_cache.h:633`), o chamador já segura `buffer_cache.mutex`. Ele lê `pending_before`, coleta `ForEachHeld` + soma dos `GatherEpoch()` (`epoch_before`), e lê **`pending_after_snap = registry.PendingApplies()`** logo **depois** de `ForEachHeld`. Se qualquer `Gather` retirou escritas antes de `ForEachHeld` e ainda não terminou `OnCachedWrites`, `OnCachedWrites` está bloqueado esperando `buffer_cache.mutex`, logo `apply_guard` **não pode sair** enquanto `LandReadDownload` segura o mutex → **`pending_after_snap != 0` é garantido**.
   - **Ação quando `pending_before != 0 || pending_after_snap != 0`:**
     - Se `entry.early == true`: **descartar a entrada inteira** (sem `WriteBlockUnsafe`, sem `gpu_modified_ranges.Subtract`, sem `early_landed.Add`; staging vai ao `async_buffers_death_ring`), contado em **`read_early_dropped_pending_apply`** (e bytes) + aviso limitado por potência de dois. A leitura cai na operação de sincronia, que chama `InvalidateGPUCache()` antes.
     - Se `entry.early == false` (leitura sob demanda em `FinishRead`): não pode descartar sem perder os bytes esperados pelo leitor, então segue `LandGuarded`, mas **conta e avisa** em **`read_back_landed_pending_apply`** (nunca silencioso, `AGENTS.md` 5.1).

2. **Janela 2 de `D1-B1` (escrita da CPU chegando depois de `ForEachHeld`, durante `WriteBlockUnsafe`) — detecção explícita:**
   - Sem parar os núcleos do convidado, qualquer flush pode correr contra um store simultâneo da CPU. Para eliminar o ponto cego no contador:
   - Logo **após** `LandGuarded(...)` terminar (ainda sob `buffer_cache.mutex`, só quando `!landing.dropped && landing.written != 0`), `LandReadDownload` faz uma **checagem pós-pouso**:
     - Recoleta `held_after`, `epoch_after` (soma dos `GatherEpoch()`) e `pending_after_write = registry.PendingApplies()`.
     - Verifica se (a) qualquer subfaixa efetivamente escrita (`entry.land` menos o que já foi pulado por `held_before`) agora cruza `held_after`, **ou** (b) `epoch_after != epoch_before || pending_after_write != 0` (um `Gather` abriu durante a escrita).
     - Se positivo: incrementa **`read_back_landed_raced_after_check`** (e bytes sobrepostos, ou `landing.written` quando `Gather` mudou o epoch), emite aviso limitado (`[ReadBack] ... CPU write arrived during landing`), e **se `entry.early == true`, remove a faixa de `early_landed`** (não a declara íntegra).
   - **Separação clara dos contadores na linha de log (sem reaproveitar nome antigo para ocultar caso):**
     - `Read back early`: `early copies dropped over held CPU writes N (B bytes), over pending apply M (C bytes)`
     - `Read back wait`: `skipped over held CPU writes N (B bytes), over pending apply M, raced after check R (D bytes)`

3. **`D1-D1` (thread do `TickFrame` pelo inventário 7.8 + isolamento de custo com chave temporária `AGENTS.md` 5.7):**
   - **Thread verificada no código (`gpu.cpp:615–641`, `renderer_vulkan.cpp:303`, `vk_rasterizer.cpp:4640–4665`, `gpu-contract-inventory.md` 7.8):** `RasterizerVulkan::TickFrame()` só é chamado por `RendererVulkan::Composite()` → `GPU::Impl::RunComposite()`. No caminho habitual roda na thread dona do `TickWork` (`GPUBack` com split, `GPU` sem split) — a mesma que já roda `InvalidateGPUCache()`. Porém, pelo inventário 7.8, uma ação de syncpoint pode chamar `RunComposite()` **fora da thread dona** (`composite_owner.Check() != Verdict::Owner`), o que criaria corrida em `GPUDirtyMemoryManager::front_buffer`.
   - **Mudança exata em `RasterizerVulkan::TickFrame()` (`vk_rasterizer.cpp:4657`):** só chamar `gpu.InvalidateGPUCache()` quando **todas** as três condições valerem:
     1. `read_back_early` está ativo (`Core::Policy::NativeReadBackEarly(...)` — zero custo nos modos sem cópia adiantada);
     2. Chave temporária **`EDEN_D1_TICKFRAME_INVALIDATE=1`** está ligada (padrão `0`, registrada em `docs/env-switches.md` com destino: apagar logo após o A/B de D1 que compara proteção sozinha vs proteção + `TickFrame` no Ocarina e no FE);
     3. A chamada está na thread dona do `TickWork` (`gpu.IsCompositeOnOwnerThread()`, lendo `composite_owner.IsCurrentOwner()`); se cair fora do dono, pula `InvalidateGPUCache()` e conta em `d1_tickframe_invalidate_off_owner` (a proteção das Janelas 1 e 2 em `LandReadDownload` continua garantindo integridade!).

4. **Verificação na nuvem (`policy-harness`, `-O2` e ASan+UBSan + mutantes + `msvc-check`):**
   - Estender `LandGuarded` / helper puro em `read_downloads.h` para aceitar `pending_apply` e `post_check` (puro e mutável), cobrindo exatamente os 3 casos da sonda do revisor em `10.44`: (a) escrita visível em `ForEachHeld` → `early` descartada; (b) escrita já recolhida por `Gather` (`pending_apply > 0`) → `early` descartada com `dropped_pending_apply`, não `early` conta `landed_pending_apply`; (c) escrita chegando após a consulta (`held_after` ou `epoch_after != epoch_before`) → `raced_after_check > 0` e não entra em `early_landed`.
   - **Critério de fechamento de D1 no Windows:** no Ocarina e no FE (`medio` + `native_read_back=trap-early-check`, comparando `EDEN_D1_TICKFRAME_INVALIDATE=0` vs `=1` na mesma sessão): `differ_reads == 0` e `differ_bytes == 0` no `trap-early-check`, `raced_after_check == 0` (ou investigado se > 0), imagem certa, e comparação de cauda do quadro, espera da `GPUBack` pela `GPURender`, custo de leituras e volume descartado entre os dois braços.

### 10.48 Contrato de implementação de `E2-3` (`e2_buffer_handoff=off|on`) e aposentadoria da trava única `e2-1` (Neon, 2026-11-27; sobre `997ca02`)

**Aposentadoria de `e2_draw_path=e2-1` (trava única):** medido em `10.39`, segurar `buffer_cache.mutex` de `CaptureHandles` até `EHalf` elevou a espera de `OnCPUWrite` nos dois jogos (Ocarina `110 → 148 ms/s`; FE `800 → 934 ms/s`) sem reduzir `GPUBack` além de `e2-1-state` (`66,8%` vs `66,9%` no FE). A consolidação da trava está **retirada** (`plan.md` 5); no A/B de `E2-2`, testa-se apenas `e2_samples_budget` sozinho e com `e2_draw_path=e2-1-state` (que cortou `−37 ms/s` na `GPUBack` do FE e `−11 ms/s` no Ocarina).

**Contrato de `E2-3` (experimento em política própria `e2_buffer_handoff=off|on`, padrão `off`, `AGENTS.md` 4.1; independe de D1/E5):**
Ataca o maior bloco restante comum aos dois jogos (`ConfigureSplitImpl` = `204,5 ms/s` no Ocarina e `161,1 ms/s` no FE, com `GPURender` ~67% ociosa):

1. **Registro plano imutável `BufferDrawRecord` no `PostedSlot` (zero alocação em regime permanente):**
   - Struct reutilizada por slot (`std::vector` pré-reservado por slot, `clear()` sem liberar memória):
     - `index_bind`: `{bool valid; PrimitiveTopology topology; IndexFormat format; u32 num_indices; u32 base_vertex; VkBuffer buffer; u32 offset; u32 size;}`
     - `vertex_binds`: `{u32 first; u32 count; std::array<VkBuffer, 32> buffers; std::array<u64, 32> offsets; std::array<u64, 32> sizes; std::array<u64, 32> strides;}` (cobre `BindVertexBuffers` e `BindVertexBuffer`, `vk_buffer_cache.h:195–197`).
     - `stage_ranges[Maxwell::MaxShaderStage]`: `{u16 begin; u16 count;}` indexando `descriptors` (`std::vector<BufferDescEntry>` com `{VkBuffer handle; VkDeviceAddress address; u32 offset; u32 size;}` — 24–32 B por entrada).
   - Em `EHalf` (`vk_graphics_pipeline.cpp:2585–2771`), sob `e2_buffer_handoff=on`:
     - `E` **não** chama `guest_descriptor_queue.Acquire`, `SeekInDraw` nem `AddBuffer`, e `TryPostDraw` pula `guest_descriptor_queue.Fits` / `CatchUpSite::DescriptorRoom` (`vk_rasterizer.cpp:2020–2023`).
     - `BufferCacheRuntime` redireciona `BindBuffer` (`vk_buffer_cache.h:369`), `BindMappedUniformBuffer` (`:203`), `BindMultiRangeStorageBuffer` (`vk_buffer_cache.cpp:1114, 1144`), `BindIndexBuffer` (`:190`) e `BindVertexBuffers` (`:197`) para gravar direto no `BufferDrawRecord*` do slot. `DrawCommandsScope` só acumula comandos reais de cópia/upload/barreira (`CopyBuffer`, `PostCopyBarrier`) quando há upload (~5% dos draws); nos ~95% restantes `slot.cont.commands.Empty() == true`.
   - Em `RHalf` (`PlayDraw` em `GPURender`, zero `buffer_cache.mutex`!):
     - `GPURender` é o único escritor ativo de `guest_descriptor_queue` (acesso serializado verificado em `10.31` item 4: `LendDraw`, `DispatchCompute` e `TickFrame` já fazem `CatchUpRender` antes!): chama `Acquire(scheduler, num_descriptor_entries, uses_descriptor_buffer)`, grava texturas + descritores de buffer de `slot.buffer_record` nos offsets de `descriptor_ranges` e fecha com `EndDrawRanges(descriptor_ranges.total)`.
     - Só chama `ReplayDetached` se `!slot.cont.commands.Empty()`; grava `BindIndexBuffer` e `BindVertexBuffers` direto no `scheduler` a partir de `slot.buffer_record`.

2. **Retenção real por tick da GPU (`render_buffer_retention` em `BufferCacheRuntime`, fechando `10.30`):**
   - **Nunca usar `DelayedDestructionRing`** (que limpa após 8 `TickFrame()` sem checar conclusão da GPU).
   - Em `BufferCache::DeleteBuffer` (`buffer_cache.h:4013–4020`), sob `e2_buffer_handoff=on`, `runtime.RetainCommandBuffer(buffer)` move o `Vulkan::Buffer` para `render_buffer_retention` (e qualquer `vk::Buffer` destruído por `multi_range_buffers` entra na mesma retenção se não for já guardado por `scheduler.IsFree`):
     - Se `!render_thread->CaughtUp()`: estado `WaitingRender { retire_packet = render_thread->Posted(), buffer }`.
     - Se `CaughtUp()`: estado `WaitingGpu { gpu_tick = scheduler.CurrentTick(), buffer }`.
   - Na coleta em `TickFrame()` (após `CatchUpRender(Submit)` e `scheduler.RefreshCommandCapture()`) e periodicamente em `E`:
     - Toda entrada `WaitingRender` com `render_thread->Played() >= retire_packet` lê `tick = scheduler.CurrentTick()` **depois** de observar `Played() >= retire_packet` e transita para `WaitingGpu { gpu_tick = tick }`.
     - Toda entrada `WaitingGpu` só é destruída quando `scheduler.IsFree(entry.gpu_tick)` (`KnownGpuTick() >= gpu_tick`) retorna `true`.
   - No fechamento (E1 Fases 3 → 4): Fase 3 (`render_thread->Stop()`) esgota os pacotes; Fase 4 (`WaitIdle()`) espera a GPU; só **depois** do `WaitIdle()` `render_buffer_retention.ClearAfterIdle()` destrói o restante.
   - `StagingBufferRef` de `BindMappedUniformBuffer` já é guardado por `staging_pool` com `scheduler.IsFree(tick)` + `capped_ticks`.

3. **Verificação na nuvem (`frame-stats-harness`, `-O2`, TSan, ASan+UBSan + mutantes + `policy-harness` + `msvc-check`):**
   - Casos puros para `render_buffer_retention` (relógio sintético de GPU atrasada > 20 `TickFrame()`, provando retenção enquanto `Played() < retire_packet`, retenção após `Played() >= retire_packet` enquanto `IsFree(gpu_tick) == false`, liberação só em `IsFree == true` ou após `Stop() + WaitIdle()`) e para `BufferDrawRecord` (múltiplos estágios, bindings esparsos de vértice e índice, zero vazamento entre slots).
   - **Alvo previsto (hipótese):** `GPUBack` `−55` a `−90 ms/s` transferidos para `GPURender` (medido no Windows contra `E2-2`, conferindo quadro, cauda, espera dos núcleos e imagem no Ocarina e no FE; antes de promover, Bananza e Pokopia). **O que derruba:** `GPURender` subir sem `GPUBack` cair ≥ metade, qualquer erro de validação/imagem/UAF, ou ganho de quadro < 2 ms no Ocarina sobre `E2-2`.

### 10.49 Pré-revisão do planejador sobre `10.47` e `10.48` (planejador, 2026-11-27; sobre `708bce1`)

- **10.47 (delta do D1): aceito.** Conferido: todo `Gather` das escritas seguradas passa por `GPU::Impl::InvalidateGPUCache`
  (`gpu.cpp:227`, `:232`); o `fence_manager.h:191`, o `vk_rasterizer.cpp` e o `gpu_thread.cpp` chamam essa função, então o
  guarda de aplicação pendente ali cobre todos os aplicadores. **[D] aceito:** a checagem pós-pouso separa dois
  contadores, `raced after check` (cruzamento visto em `ForEachHeld`) e `gather during landing` (época mudou, sem saber se
  cruzou); o critério do Windows exige 0 no primeiro e lê o segundo como volume. Codador Sonnet.
- **10.48 (E2-3): aceito como experimento** (`e2_buffer_handoff`, padrão `off`), codador Opus sozinho, depois do D1. O
  codador confere antes: (1) que toda destruição de `VkBuffer` que um slot pode citar passa pela retenção (inclusive o
  coletor de lixo e os `multi_range_buffers`); (2) que nenhuma leitura de E sobre o `guest_descriptor_queue` sobra com a
  política ligada; (3) que o draw emprestado e o `DispatchCompute` seguem pelo caminho antigo. Fica `e2_draw_path=e2-1`
  retirado (`10.48`, `plan.md` 5), a apagar no mesmo lote do E2-3.
- **Leitura do delta do D1 (10.50): aprovado na pré-revisão.** O pouso segue 10.47 com os dois contadores pedidos; os
  desvios de 10.50 ficam. A entrega veio em partes: o planejador corrigiu três mutantes que não compilavam com `-Werror`
  (`7bf5a68`, `5ead90f`, `c1fcf63`, erro do executor, não morte) e conferiu os 29 `rdl-d1-*` derrubados por asserção, o
  `msvc-check` no HEAD (13 arquivos, 0 achados) e o `stats_sites` (0 problemas, depois de `7810620`, falha do E2-2 que a
  pré-revisão de 10.46 deixou passar). Com a chave em 0, o `TickFrame` não aplica mais as seguradas por quadro.
- **Leitura do E2-3 (10.51): aprovado na pré-revisão.** As três conferências de 10.49 vêm com `arquivo:linha` e os
  desvios de 10.51 ficam. **[D] aceito, a lacuna declarada:** com a fila cheia, o `Acquire` de R chama `WaitWorker`
  segurando `texture_cache.mutex`; o `WaitWorker` só espera o worker do Vulkan esvaziar a fila e executar
  (`vk_scheduler.cpp`, `Scheduler::WaitWorker`), e os comandos gravados não tomam essa trava: espera, não trava mútua;
  rara depois que a fila cresce (`vk_update_descriptor.cpp`, `Acquire`). A fiação no runtime e no pipeline não tem caso
  (não compila na nuvem): a primeira compilação real é o build do Windows.

### 10.50 Relato: delta do D1, aplicação pendente e corrida no pouso, chave do TickFrame (codador, 2026-11-27; `4f0b634..41eb8b9`)

```text
Item: D1 delta (10.47 itens 1 a 4, com 10.49). Commits: `4f0b634..41eb8b9` (6 commits: `60f20fc` guarda, `35bebe7` pouso, `4374edb` chave do TickFrame, `94e6c8f`, `ba9ceed` e `41eb8b9` ajustes de mutantes). Relato: `critical-path-study.md` 10.50.
Harnesses: policy-harness: 123 casos puros (9 novos), -O2 e ASan+UBSan, 3 ordens cada; list-diag-harness: completo (-O2, TSan, ASan+UBSan, 2 grãos, ordem aleatória), 1 caso novo; back-stats-harness: 48 casos / 1278 asserções, -O2 e ASan+UBSan; composite_owner: 7 casos / 45 asserções (1 novo, compilado à parte); stats_sites.py --check: 1 problema anterior (E2-2, dois sítios `!zpass_charged`; não é deste delta).
Mutações: 29 de 29 `rdl-d1-*` derrubadas por asserção (19 novos; os 3 `pending` e os 16 restantes em rodadas separadas, após corrigir o -Werror de 7 mutantes que davam erro do executor, não kill); controles do executor 11 de 11, baseline 0 de 125; list-diag: 3 mutantes manuais do guarda derrubados; composite_owner: 2 derrubados, 1 equivalente (`owner != 0`, o token nunca é 0).
msvc-check: `sh tools/msvc-check/run.sh 4f0b634`, 0 achados (12 arquivos verificados, 0 parciais, 0 não verificados).
Não compilou na nuvem: `buffer_cache.h` (templates; só `LandObserved` puro e o msvc-check), `vk_rasterizer.cpp`, `gpu.cpp`.
Só o Windows confirma: `raced after check` em 0; `gather during landing`, `over writes a Gather took` e `dropped ... over writes a Gather took` lidos como volume; `differ_reads == 0` e `differ_bytes == 0` no `trap-early-check` em Ocarina e FE, com `EDEN_D1_TICKFRAME_INVALIDATE=0` contra `=1`; a linha `[D1] EDEN_D1_TICKFRAME_INVALIDATE=` no log.
Custo esperado: por `InvalidateGPUCache` (todo), um `fetch_add` e um `fetch_sub`; por pouso (23 a 145/s), duas passadas do registro (4 guardas cada) e 3 leituras de `PendingApplies`, a segunda passada só se algo foi escrito, mais uma lista das peças escritas (vetor com 16 inline); por quadro, nada com a chave em 0. Não medido.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Busca (10.49):** só `GPU::Impl::InvalidateGPUCache` chama `GatherAll` / `GatherGPUDirtyMemory` / `Gather` fora de testes (`gpu.cpp`; `core.cpp` `System::GatherGPUDirtyMemory` é a própria rotina). Nenhum outro.
- **Desvio:** a decisão do pouso e da checagem ficou num helper puro único (`read_downloads.h` `LandObserved`, com `CheckAfterLanding`), para o `policy-harness` cobrir também a retirada de `early_landed`; o `buffer_cache.h` só passa os efeitos e a leitura do estado.
- **Lacuna decidida:** `gather during landing` não conta quando o pouso já via aplicação pendente (evita contar duas vezes); a retirada de `early_landed` vale para todas as faixas `clean` da entrada, não só a que correu; `raced_bytes` conta duas vezes um byte de peças sobrepostas; a checagem pós-pouso só roda se algo foi escrito.
- **Mudança de padrão (10.46):** com a chave em 0 o `TickFrame` deixa de aplicar as escritas seguradas por quadro (o `e2c8c6e` o fazia sempre); só com `trap-early`, a chave e a thread dona ele aplica.
- **Surpresa:** mutante que só remove o uso de um parâmetro não compila com -Werror e o executor o conta como erro; 7 mutantes foram reescritos para manter o parâmetro em uso.

### 10.51 Relato: E2-3 como experimento `e2_buffer_handoff` e a trava única `e2-1` apagada (codador, 2026-11-27; `fc09d39..a694bde`)

```text
Item: E2-3 (10.48 itens 1 a 3, com 10.49) atrás de `e2_buffer_handoff=off|on`, padrão `off`, e a retirada de `e2_draw_path=e2-1`. Commits: `fc09d39..a694bde` (3 commits: `9a7fb08` retira `e2-1`, `3c31ee0` política e partes puras, `a694bde` fiação; mais este relato). Branch `coder/e2-3-buffer-handoff`, sem push. Relato: `critical-path-study.md` 10.51.
Harnesses: frame-stats-harness: 580 casos / 6012703 asserções nos três builds (-O2, TSan, ASan+UBSan; 12 casos novos `[e2-buffer-handoff]`); policy-harness: 124 casos / 1955 asserções (seis execuções; 1 caso novo) e as seleções de 1 caso; back-stats-harness: 48 casos / 1278 asserções (seis execuções); `stats_sites.py --check`: 124 sítios, 0 problemas (2 sítios novos `policy-line`).
Mutações: `e2-buffer-handoff-mutants.py` 35 de 35 derrubadas por asserção (controle 0 de 12; controles do executor 11 de 11); `policy-harness/mutants.py` por nome, 16 de 16 (`e2-*`, `e2sb-*`, `e2bh-*`; controle 0 de 126); `e2-draw-path-mutants.py` por nome, os 5 tocados pela retirada de `e2-1` (controle 0 de 7), os outros 22 só compilados.
msvc-check: `sh tools/msvc-check/run.sh fc09d39`: 16 arquivos, 16 verificados, 0 parciais, 0 não verificados, 0 falhas; 0 achados.
Não compilou na nuvem: `vk_rasterizer.cpp`, `vk_graphics_pipeline.cpp`, `vk_buffer_cache.cpp`, `renderer_vulkan.cpp` (só `msvc-check`, inteiros); templates do `buffer_cache_base.h`; `back_thread_stats.cpp` pelo back-stats-harness.
Só o Windows confirma: o A/B (`windows-pending.md`, contra `e2_samples_budget=e2-2`); `[E2BufferHandoff]` uma vez no log; `record faults` em 0 e a retenção sem crescer sem limite no trecho `e2_buffer_handoff=` da linha `Render thread`; nenhum erro de validação Vulkan; imagem certa.
Custo esperado: com `off`, por draw postado, um bool gravado e testado no slot, o teste de `EChecksQueueRoom` e dois `SetDrawRecord` (ponteiro); por metade, três bools no `ConfigureSplitImpl`; no runtime, um teste de ponteiro nulo por descritor de buffer e por bind de índice e de vértice, e um bool por `DeleteBuffer` e por `TickFrame`; o `PostedSlot` cresce ~1,4 KB por lugar (64 lugares), sem uso com `off`. Previsto com `on` (10.48, hipótese): `GPUBack` −55 a −90 ms/s passados à `GPURender`. Não medido.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Conferência (1), toda destruição de `VkBuffer` que um slot pode citar (verificado por leitura):** os buffers do cache só saem por `BufferCache::DeleteBuffer` (`buffer_cache.h:4043`), que chama `RetainCommandBuffer` (`:4105–4106`) → `RetainForRender` (`vk_buffer_cache.cpp:477–518`): coletor de lixo (`buffer_cache.h:131`), buffer de índice inline (`:2641`) e recriação por crescimento, que é junção com `DeleteBuffer` das sobreposições (`:3536`; não há redimensionamento no lugar de `Vulkan::Buffer`). O `ReleaseCommandReference` do diagnóstico (`buffer_cache_base.h:273–281`) passa pela retenção também. Antes dela continuam a `wfi_retention` (`vk_buffer_cache.cpp:478–485`) e o `command_pin`. Fora da retenção, já guardados por `scheduler.IsFree` com o tick lido na aposentadoria: `multi_range_buffers` (`RetireEntry` e `DrainRetired`, `vk_multi_range_buffer.cpp:172–234`) e os staging e uniformes mapeados (`vk_staging_buffer_pool.cpp:263–281`, `:358–391`; o stream buffer nunca é destruído e suas regiões seguem `AreRegionsActive`, `:248–252`). Vale porque nenhuma submissão cai entre o post de um pacote e o play dele (`MaybeSubmitAfterPlay`, `vk_rasterizer.cpp:2233–2253`, só com nada postado depois; E só submete alcançado; o `IsFree` é o capado, `vk_scheduler.h:231–238`). O `null_buffer` nunca é destruído; as tabelas de quad, o passe de 8 bits e as views de texel não entram num registro (recusados, `vk_buffer_cache.cpp:1231`, `:1242`, `:1271`; `vk_buffer_cache.h:294–297`).
- **Conferência (2), E e o `guest_descriptor_queue` com a política ligada (verificado por leitura):** a metade de E não adquire, não lê `UpdateData`/`DrawStart` nem preenche o padrão (`vk_graphics_pipeline.cpp:2590–2598`, `AcquiresQueue` falso), não faz `SeekInDraw`/`OffsetInDraw` (`:2806–2812`), nem `EndDrawRanges` (`:2862–2864`) nem `CountUnwritten` (`:2887`); os descritores do runtime vão por `AddBufferDescriptor` (`vk_buffer_cache.h:230`, `:398–411`; `vk_buffer_cache.cpp:1189`, `:1219`), e o texel é recusado antes do `UsesDescriptorBuffer` (`vk_buffer_cache.h:294–297`); o `TryPostDraw` pula `Fits` e `DescriptorRoom` (`vk_rasterizer.cpp:2086–2087`). Os usos de E que sobram correm com R alcançado: compute (`vk_compute_pipeline.cpp:179`, depois de `CatchUpRender(DispatchCompute)`, `vk_rasterizer.cpp:3407`), o `TickFrame` (`:4739`, depois de `CatchUpRender(Submit)`); o corpo legado (`vk_graphics_pipeline.cpp:1648`, `:1761`) nunca é postado (sem corpo dividido o draw é emprestado).
- **Conferência (3), caminho antigo para o resto (verificado por leitura):** `LendDraw` (`vk_rasterizer.cpp:1606–1643`) roda o corpo inteiro em R sem continuação, então `RecordsOnE`/`WritesOnR` dão falso (`vk_graphics_pipeline.cpp:1791–1798`), e o `draw_record` do runtime só é posto e tirado em volta da metade de E (`vk_rasterizer.cpp:2161`, `:2166`); `DispatchCompute` idem, inteiro em E; o caminho síncrono (`render_thread` não `on`) deixa a política inativa (`Active`), e sem `StartBufferHandoff` o `RetainForRender` devolve falso e o anel segue como antes.
- **Desvios do desenho (10.48), decididos pelo mais simples (`docs/roles/coder.md` 1):** (1) dentro da metade de E o pacote de retirada é o do próprio draw (`max(cont->number, Posted)`), não `Posted()`: a junção que apaga uma sobreposição copia dela no pacote que E prepara. (2) "Alcançado" na retenção é `Played() >= retire_packet`, lido antes do tick, em vez de `CaughtUp()`; usa-se `PostedPublished()` (atômico), porque a retenção também corre em R num corpo emprestado. (3) Os binds de vértice ficam como as chamadas em ordem (corridas `first`, `count`), não um só `first`/`count`: `BindHostVertexBuffers` faz uma chamada por corrida contígua (`buffer_cache.h:1827–1866`). (4) Texel, transform feedback, tabela de quad, conversão de índice e o bind de vértice único são recusados no registro (exceção contada em `record faults`; esses draws já são emprestados pelo `ClassifyTwoStage`). (5) Faixa de estágio do registro diferente da do pipeline em R: contada em `record faults` e logada, o draw segue (o caminho antigo escrevia o mesmo). (6) Coleta no `TickFrame` (com `RefreshCommandCapture`) e a cada retenção, sem refresh. (7) A limpeza depois do `WaitIdle` está no `DrainWorker` do renderer e no fallback do destrutor do rasterizador, depois do `Finish`. (8) `wfi_retention`, `multi_range_buffers` e staging ficam como estão (ver conferência 1). (9) Para o "E ainda chamando `Fits`" virar mutante, as decisões de quem toca a fila por metade são funções puras do header (`RecordsOnE`, `WritesOnR`, `AcquiresQueue`, `EChecksQueueRoom`).
- **O que ficou sem trava e por quê (experimento):** o registro é escrito por E antes do post e lido por R depois de pegar o pacote (a publicação do anel). A retenção corre sob `buffer_cache.mutex` (E, ou R num corpo emprestado com E parado). Com fila cheia, o `Acquire` agora corre em R e pode chamar `WaitWorker` segurando só `texture_cache.mutex` (antes era E, que alcançava R antes, PD2-E4-B2); a realocação da fila não tem mais draw postado apontando para ela.
- **Testes (puros, o header real, buffers e relógios modelo):** quem toca a fila por metade e slot; registro com estágios vazios e cheios em ordem, binds de vértice esparsos (`0–1`, `5`, `9`) com e sem estado dinâmico estendido e o último índice valendo, recusa de mais de 32 vínculos e de spans desiguais, dois slots alternados sem nada do draw anterior, capacidade fixa depois do aquecimento em 1000 draws; retenção com R parado abaixo do pacote por 25 quadros e a GPU 30 quadros atrasada, o tick lido depois do progresso de R (na coleta e na retenção), cada transição na fronteira, quatro buffers livres numa coleta só, e a limpeza só depois de `Stop` e `WaitIdle`.
- **Não reproduzido nem medido:** ganho, imagem, erros de validação e espera dos núcleos dependem do Windows.

### 10.52 Relato: A/B do E2-2, do E2-3 e do D1 no Ocarina e no FE (testador, 2026-11-27; build `ee9a6731`)

Rodada de `handoff-tester.md` 1. Release `ee9a6731`, `medio`, Ocarina embaixo da sacada (`arm.py`) e FE na praça
(`fe_arm.py`). Janela de 30 s, do `quit` − 36 ao − 6, com `perf_report --from/--to`; médias das linhas de relatório na
mesma janela. Braços: `off`; `e2-2` = `e2_samples_budget=e2-2`; `+state` = `e2-2` com `e2_draw_path=e2-1-state`;
`+handoff` = `e2-2` com `e2_buffer_handoff=on`; `D1-0` e `D1-1` = `native_read_back=trap-early-check` com
`EDEN_D1_TICKFRAME_INVALIDATE=0` e `=1` (sem `e2_samples_budget`). Ocarina: uma partida por braço, 12:54 a 13:05. FE:
duas rodadas dos quatro braços E2 e uma de cada D1. A primeira partida (`off`) foi às 13:08; as outras, de 17:01 a
17:15, depois da pausa da conta. Uma partida `e2-2` das 13:10 foi descartada: o portão do `fe_arm.py` não viu a praça
(ressalvas). Medido; nenhum braço foi repetido no Ocarina, então o ruído dele não foi medido.

**Ocarina** (`back`/`render` = `Threads:`, % da janela; espera = `E waited for R` por sítio, ms/s; recusas =
`run on E for samples room`, /s):

| Braço | Quadro (média / mediana) | `1% low` | >40 ms/min | `back` / `render` | emprestados/s (`Back thread`) | recusas/s | espera `query` / `lend draw` / `parked` |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `off` | 34,2 / 33,2 ms | 21,8 | 86 | 75,8 / 36,2 | 560 | 1.532 | 31,4 / 0,8 / 9,7 |
| `e2-2` | 33,6 / 32,8 | 22,5 | 96 | 75,4 / 35,5 | 3,8 | 652 | 33,3 / 0,1 / 0,1 |
| `+state` | 32,9 / 32,1 | 23,5 | 64 | 75,3 / 37,0 | 5,3 | 696 | 36,5 / 0,1 / 0,2 |
| `+handoff` | 33,4 / 32,5 | 22,5 | 76 | 75,9 / 36,9 | 3,5 | 666 | 33,9 / 0,1 / 0,1 |
| `D1-0` | 48,5 / 48,2 | 17,4 | 1.238 | 55,9 / 23,4 | — | — | — |
| `D1-1` | 47,6 / 47,5 | 18,8 | 1.257 | 55,8 / 22,7 | — | — | — |

**FE** (rodada 1 / rodada 2):

| Braço | Quadro (média) | `1% low` | >40 ms/min | `back` / `render` | emprestados/s | recusas/s | `E waited for R` total, ms/s | `OnCPUWrite`, ms/s |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| `off` | 37,6 / 36,7 ms | 18,9 / 19,7 | 322 / 232 | 71,0 / 28,8; 70,8 / 28,2 | 268 / 254 | 243 / 228 | 94,6 / 89,1 | 807 / 804 |
| `e2-2` | 37,1 / 36,9 | 21,0 / 20,3 | 272 / 252 | 69,3 / 28,4; 68,8 / 27,7 | 69 / 68 | 43 / 42 | 92,8 / 85,9 | 771 / 777 |
| `+state` | 36,4 / 36,6 | 19,0 / 18,2 | 244 / 266 | 67,5 / 28,1; 67,2 / 28,1 | 72 / 71 | 45 / 44 | 88,0 / 89,6 | 916 / 908 |
| `+handoff` | 36,6 / 36,6 | 18,2 / 19,8 | 258 / 260 | 68,1 / 28,8; 69,1 / 28,9 | 74 / 72 | 47 / 45 | 91,9 / 89,8 | 844 / 825 |
| `D1-0` | 36,9 | 20,1 | 318 | 70,6 / 27,7 | 289 | 263 | 86,0 | 747 |
| `D1-1` | 37,0 | 20,3 | 304 | 70,5 / 28,0 | 283 | 258 | 90,0 | 772 |

- **Ruído no FE:** entre as rodadas, o `off` variou 0,9 ms e os braços E2, até 0,7 ms. A primeira partida `off` (13:08)
  é de outro lote, quatro horas antes das demais; a do mesmo lote é a da rodada 2. A janela do `off` da rodada 1 caiu
  em 73 a 103 s de log (carga lenta, chegada aos 57,9 s); as outras, em 48 a 78 s (chegada aos ~33 s).
- **E2-2:** `[E2SamplesBudget]` sai uma vez nos braços com a política e não sai nos outros. Em todos os braços com `e2-2`:
  `other` 0, `zpass bit against R's register` 0, `samples drains in a posted packet` 0, nenhuma linha `the samples counter
  drained`, `uncharged draws 0/s, clears 0/s`. Pacotes pagos por cauda de passos: Ocarina 456 a 496/s, de relatórios
  2,5 a 10/s; FE 128 a 138/s e 0/s. Selos pagos por relatório de 4 s no Ocarina: `full` 0, `slices` ~1.250 a 1.415,
  `reset` ~250 a 400. Os emprestados caem (Ocarina ~560 → ~4/s; FE ~260 → ~70/s, `lent by reason: handle tables`), e
  `parked for lent body` cai a ~0. A espera em `query` (Ocarina 31 a 37 ms/s) não cai. No Ocarina, a linha
  `Back thread` passa a contar ~4 draws/s com `e2-2` (são os emprestados), e o `perf_report` dá `draws per frame 0`.
- **E2-3 (`+handoff`):** `[E2BufferHandoff]` sai uma vez. `record faults` 0; `descriptor room` 0/s; draws com registro
  ~82.000/s no Ocarina (descritores escritos por R ~700.000/s). Buffers retidos: Ocarina 2/s, FE 0,4/s, todos
  destruídos no mesmo ritmo; `waiting now for R` no máximo 2 e `for the GPU` no máximo 1. Nenhuma linha com `VUID` ou
  `Validation Error` no log (a camada de validação não estava ligada). Nenhuma queda nem travamento. **A linha dos
  retidos destruídos depois do `WaitIdle` não aparece no fechamento** (procurado de `Debug server quit` ao fim do log,
  Ocarina). Contra `e2-2`: `back` 75,4 → 75,9 % no Ocarina e 69,1 → 68,6 % no FE (média das rodadas); quadro −0,2 ms no
  Ocarina (uma partida) e −0,4 ms no FE (37,0 → 36,6, média das rodadas).
- **D1:** `[D1] EDEN_D1_TICKFRAME_INVALIDATE=0 (from the environment)` e `=1` uma vez cada, e `=0 (default)` nos outros
  braços. `differing 0 reads, 0 bytes` em todos os relatórios dos quatro braços D1. **`raced after check` deu 1 no
  Ocarina nas duas chaves**: `D1-0` aos 92,7 s (1.480 bytes) e `D1-1` aos 84,7 s (1.792 bytes), as duas na janela. No
  FE, 0. `frame-end InvalidateGPUCache skipped off the TickWork thread` 0. Na janela do Ocarina (`D1-0` / `D1-1`):
  `gather during landing` 15 / 21,6 por relatório; `landings over writes a Gather took` 2,6 / 4,7; `early copies dropped
  over held CPU writes` 4,4 / 5,3; `over writes a Gather took` 15,4 / 15,9; `Back thread waits: Finish` 1.350 / 1.384/s,
  319 / 325 ms/s. No FE: `Finish` 44/s, ~33 ms/s nas duas chaves, contra 27/s e ~15 ms/s nos braços sem D1.
- **`[SessionLifecycle]`:** `refused_remaps=0`, `owner_fallbacks=0` e `violations=0` nas 16 partidas; `audio renderer
  manager stopped` uma vez em cada.
- **Imagem:** certa nos 16 prints (Ocarina `step-09`; FE o `step-01` da rota da cena). Sombras e oclusão iguais ao
  `off` a olho.
- **Ressalvas:** o `off` do Ocarina deu 34,2 ms, contra 30,2 ms no 10.39 (`130b9023`), às 06:46. A causa não foi
  investigada; a hipótese é a máquina, como o patamar do FE no 10.39. Com `e2-2`, a linha `Back thread` conta só os
  emprestados (~70/s na praça), e o portão do `fe_arm.py` (≥ 100 draws/s) não viu a praça. Ele agora aceita também
  `draws posted` ≥ 50.000/s na linha `Render thread` (praça ~83.000/s; menus e carga até 24.000/s), provado em 9
  partidas (`debug-server.md` 4.9).
- **Não rodou:** a suíte `tests.exe`, o Bananza, o Pokopia (pedidos antes de promover o E2-3), o perfil de CPU e o ETL
  (ficam com o usuário), e uma segunda partida por braço no Ocarina.
- **Logs:** zip `022aeae` no branch `logs` (`2026-11-27/vibeden-logs-20261127-171919.zip`, 17 partidas, inclusive a
  descartada).

### 10.53 Fechamento de `10.52` e experimento 1: `EXP35` (`held_write_answer=collect-clean|collect-all`) (Neon, 2026-11-27; sobre `1fc6639`)

Decisão com o usuário (2026-11-27): **sem estudo novo e sem ETL novo** (o ETL e o perfil de CPU de `a8e735f` em `9.5` já
mostram o gargalo). Ordem direta: limpeza de `10.52` → experimento **1** (`EXP35`, ataca o gargalo do FE e a disputa de
trava que comeu ganhos da `GPUBack`) → experimento **2** (tirar trabalho real dos 3 blocos grandes da `GPUBack` no
Ocarina: `ConfigureSplitImpl` `204 ms/s`, `KeplerCompute`/`DispatchCompute` `128 ms/s`, ponte `E→R` `111 ms/s`).

1. **Limpeza de `10.52` (antes ou junto do experimento 1):**
   - Apagar `E2-3` (`e2_buffer_handoff`) e `e2-1-state` (`e2_draw_path`): 0 ms de ganho medido (`10.52`).
   - Manter `E2-2` (`e2_samples_budget`, padrão `off`) desligado como fundação (corta emprestados sem custo).
   - **D1:** apagar a chave temporária `EDEN_D1_TICKFRAME_INVALIDATE` e o `InvalidateGPUCache` de fim de quadro em
     `TickFrame` (`10.52`: sem redução de descartes ou `raced` sobre `D1-0`, e `differing 0 reads, 0 bytes` nos 4 braços).
     Manter a proteção `D1-0` (`pending_applies_` + contador `raced_after_check`, que pegou 1 corrida de ~1,5 KiB numa
     aterrissagem `early` de 368 KiB sem divergência de bytes).
2. **Experimento 1 — `EXP35` ampliando `held_write_answer` (`AGENTS.md` 2 e 4.1; reaproveita `HeldWriteMirror` + `SessionGpuWrittenPages`):**
   - **Política (`src/core/policy_registry.h`):** ampliar `held_write_answer` de `lock|mirror` para
     `lock|mirror|collect-clean|collect-all`, **mantendo `mirror` (índice 1) como padrão**. Com `lock` ou `mirror`, o
     caminho atual fica 100% intacto (`held_write_answer_mirror` segue `true` em `mirror`, `collect-clean` e
     `collect-all`, preservando `HeldWriteMirror`, `gpu_list_reads` e `CompleteGuestCpuWrite`).
   - **Caminho sem trava (`src/video_core/buffer_cache/held_write_mirror.h`, `buffer_cache_base.h`, `vk_rasterizer.cpp`):**
     - `collect-clean` (`EXP35=1` do `xFritchx`, `core/memory.cpp:1329`): se `AnswerHeld(addr, size)` for `true`, igual a
       `mirror`; senão, se `gpu_written_lists` estiver ativo e `addr != 0 && size != 0 && !SessionGpuWrittenPages().Any(addr, size)`,
       registra `(addr, size)` em `PendingHeldAnswers()` (preservando o recheck `acq_rel` de `listed` em
       `CompleteHeldAnswers` / `LW-B1`) e retorna `Covered`.
     - `collect-all` (`EXP35=2` do `xFritchx`): se `addr != 0 && size != 0 && !listed.Any(addr, size)` (qualquer página
       dentro do espaço de endereços fora das páginas de lista conhecidas), registra em `PendingHeldAnswers()` e retorna
       `Covered`. Só páginas em `listed` caem em `OnCPUWrite` com `buffer_cache.mutex`.
     - **Atenção:** `HandleRasterizerWrite` coleta normalmente em `gpu_dirty_managers[core]` e `InvalidateGPUCache` →
       `OnCachedWrites` aplica em lote (`texture_cache.WriteMemory`, `buffer_cache.CachedWriteMemory` que já delega páginas
       limpas para `WriteMemory`, `pipeline_cache.InvalidateRegion`). `VerifyHeldMirror` (`verify`) só confere respostas do
       espelho `held`, não as coletas limpas. Não gravar `last_address` (a leitura de `SessionGpuWrittenPages`/`listed` é
       um load relaxado e evita erro se a página virar lista depois).
   - **Rastro (`AGENTS.md` 4.1 e 5.6):** linha única `[HeldWriteAnswer]` com o modo ativo na abertura; contador atômico de
     escritas coletadas sem trava por este modo impresso em `medio` (na linha `Held write answers` ou própria), junto ao
     `OnCPUWrite` e ao `E waited for R` (`invalidate`, pois `OnCachedWrites` chama `CatchUpRender` em
     `vk_rasterizer.cpp:4257`).
   - **Previsão e derrubada:**
     - **FE:** no ETL (`9.5`), `OnCPUWrite` trava `GPU` (`132 ms/s` → `GPUBack` parada `120 ms/s`) + `GPUBack` direto
       (`44 ms/s`) = teto `~164 ms/s`. Previsto: `OnCPUWrite` cai de `~800 ms/s` para `< 100 ms/s` e o quadro cai **−2 a
       −5 ms** (2 rodadas `medio`: `mirror` vs `collect-clean` vs `collect-all`).
     - **Ocarina:** teto `~65 ms/s` no ETL; previsto **−0,5 a −2 ms**, sem regressão.
     - **Derruba:** imagem errada, travamento, regressão > 1 ms em qualquer jogo, ou FE sem queda clara de `OnCPUWrite` e
       sem ganho de quadro/`1% low` nos dois modos (nesse caso, apaga os modos novos no commit seguinte).
3. **Passo 2 (após o A/B de 1):** experimento direto num dos 3 blocos da `GPUBack` no Ocarina (`DispatchCompute` postado
   na `GPURender` — `63–128 ms/s` — ou corte real dentro de `ConfigureSplitImpl` `204 ms/s`).


### 10.54 Pré-revisão do planejador sobre `10.53` (planejador, 2026-11-27; sobre `8c1d163`)

- **Limpeza (`10.53` item 1): aceita**, classe mecânica; um commit por retirada (E2-3, `e2-1-state`, chave do D1 com o
  `InvalidateGPUCache` do `TickFrame`), testes e mutantes das partes apagadas saem junto. `e2_draw_path` fica sem modo
  além de `off`: a política inteira sai, com a linha de `env-switches.md`.
- **EXP35 (`10.53` item 2): aceito como experimento**, padrão `mirror`. A escrita coletada sem trava segue no
  `gpu_dirty_managers` e é aplicada em lote no `InvalidateGPUCache`, a mesma classe das seguradas de hoje. O codador
  confere antes, com `arquivo:linha`: que toda leitura da GPU de uma página coletada passa por uma operação que chama
  `InvalidateGPUCache` antes (o argumento do `mirror`, agora para páginas fora de lista), e que o D1 (`10.50`) continua
  vendo essas escritas pelo `ForEachHeld`/`PendingApplies`.
- **Ordem:** limpeza, depois EXP35 (os dois tocam `policy_registry.h`, `vk_rasterizer.cpp` e `env-switches.md`).
- **Leitura da limpeza (10.55): aprovada.** Conferido: `maxwell_3d.cpp`/`.h` voltaram idênticos ao de antes do E2-1
  (`9dfe157`); o que difere em `render_view.h` e `vk_rasterizer.cpp` contra essa base é do E2-2 e posterior. O planejador
  acertou `handoff-tester.md` 1 e a linha do D1 em `findings.md`, que citavam o que saiu.
- **STOP do EXP35 decidido: relaxado declarado (opção a; `AGENTS.md` 4.1).** O codador mostrou que, com
  `collect-clean`/`collect-all`, uma página limpa escrita pela CPU no meio de uma lista já em execução só chega aos
  caches no próximo `InvalidateGPUCache` (submit, fence, sync de leitura, `MemOpB`); o acquire de semáforo do
  `puller.cpp` não aplica as seguradas. É a janela que o `mirror` já aceita para páginas da GPU, agora também para as
  limpas, e o `EXP35` da referência roda assim. Não se fecha com custo no acquire. Rastro: com um modo `collect-*`
  ativo, o acquire de semáforo conta quando há escrita coletada e não aplicada (`ForEachHeld` não vazio ou
  `PendingApplies` ≠ 0), na linha `Held write answers`; o que derruba inclui esse contador acompanhar imagem errada.
- **Sobre 10.56 (desenhista):** o contador acima usa o teste sem trava de 10.56 item 2, não `ForEachHeld` (retirado:
  travaria os coletores a cada acquire). A reordenação de `OnCachedWrites` (10.56 item 1) vale só com `collect-*` ativo;
  com `lock`/`mirror` a função fica como hoje. Passo 2 na ordem de 10.56 item 4: `OCCL_LEAN`, uniform bank sinalizado,
  `DispatchCompute` postado e esperas de `query`/`flush`.

### 10.55 Relato: limpeza de 10.52 (E2-3, E2-1 e a chave do D1 apagados) (codador, 2026-11-27; `a765c36..3430221`)

```text
Item: limpeza de 10.53 item 1 (aceita em 10.54). Commits: `a765c36..3430221` (3 commits: `e5d4510` E2-3, `9bc06e2` E2-1, `3430221` chave do D1). Branch `coder/cleanup-10-52`, sem push. Relato: `critical-path-study.md` 10.55.
Harnesses: frame-stats-harness: 560 casos / 6008446 asserções, três builds (580 antes; saem 12 do E2-3, 7 do E2-1, 1 do composite_owner); policy-harness: 123 casos / 1876 asserções, seis execuções (124 antes; sai 1 do E2-3, entra 1 de política aposentada); back-stats-harness: 48 casos / 1278 asserções; stats_sites.py --check: 122 sítios, 0 problemas. list-diag-harness: não rodou (nada que ele cobre foi tocado).
Mutações: policy-harness/mutants.py por nome, 9 de 9 derrubadas (`e2sb-*` x6, `dce-default-early-no-flush`, `dce-projection-reads-neighbour`, `retired-e2-draw-path-named` novo; controles do executor 11 de 11); composite-owner-mutants 5 de 5 (controle 0 de 6). Apagados com a política: `e2bh-*`, `e2-*` (5) e os dois scripts `e2-*-mutants.py`.
msvc-check: `sh tools/msvc-check/run.sh a765c36`: 18 arquivos, 18 verificados, 0 parciais, 0 não verificados, 0 falhas; 0 achados.
Não compilou na nuvem: `vk_rasterizer.cpp`, `vk_graphics_pipeline.cpp`, `vk_buffer_cache.cpp`, `renderer_vulkan.cpp`, `gpu.cpp`, `back_thread_stats.cpp` (este, pelo back-stats-harness), templates do `buffer_cache_base.h`; só `msvc-check`.
Só o Windows confirma: build; a linha `Render thread` sem os trechos `e2_draw_path=` e `e2_buffer_handoff=`; nenhuma linha `[E2DrawPath]`, `[E2BufferHandoff]` nem `[D1] EDEN_D1_TICKFRAME_INVALIDATE`; `EDEN_POLICY` com um dos dois nomes dá erro de política desconhecida.
Custo esperado: nenhum (cada retirada deixa o caminho exatamente como estava com `off`/chave em 0; sai um teste de modo por draw postado, um OR por `ProcessCBBind` e os bools do slot).
Lacunas locais decididas: nenhuma de contrato; ver abaixo.
Parei por: fim da entrega.
```

- **Busca antes de apagar (0 referências em `src/` e `tools/` depois):** `e2_buffer_handoff`, `E2BufferHandoff`, `BufferDrawRecord`, `RenderBufferRetention`, `RetainForRender`, `StartBufferHandoff`, `ReplayBufferRecord`, `RecordsOnE`, `WritesOnR`, `AcquiresQueue`, `EChecksQueueRoom`; `e2_draw_path`, `E2DrawPath`, `CbufDirtyMask`, `cbuf_dirty`, `PageWordReader`, `CompactState`, `e2_mode`, `kE2DrawPathModes`; `d1_tickframe_invalidate`, `EDEN_D1_TICKFRAME_INVALIDATE`, `d1_tickframe_invalidate_off_owner`, `IsCompositeOnOwnerThread`, `IsCurrentOwner`. As duas últimas só o `TickFrame` usava; saíram com o teste de `composite_owner.cpp`.
- **Forma:** E2-3 por reversão dos dois commits dele (`fee6b5a`, `962ca9a`, limpa); E2-1 à mão (os cinco commits dele têm vizinhos de E2-2 e E2-3 no mesmo código); `FillStages` volta a `const`, `Fill` e `CaptureHandles` perdem o parâmetro e o pacote leva o `draw_state` inteiro.
- **Lacuna decidida (D1):** apagou-se também o comentário e a chamada de `InvalidateGPUCache` do `TickFrame` (com a chave em 0 ela já não rodava, 10.50); a proteção do pouso (`pending_applies_`, `raced after check`) não foi tocada.
- **Teste novo:** `policy e2_draw_path and e2_buffer_handoff are retired` (nomear qualquer um é política desconhecida, erro); o mutante `retired-e2-draw-path-named` o derruba por asserção (7 casos caem com o nome de volta, entre eles o dele).
- **Não apagado:** `e2_samples_budget` (E2-2) intacto; `findings.md` e `handoff-tester.md` seguem citando os braços medidos em 10.52 (histórico, não vigente); `docs/plan.md`, `docs/inbox/*` e `docs/handoff-planner.md` não foram editados.

### 10.56 Conferência anti-patinação de `EXP35` e do Passo 2 contra `10.52`, `9.5` e o preset real do `xFritchx` v6.2 (Neon, 2026-11-27; sobre `55c5742`)

Três armadilhas concretas encontradas antes da rodada do `EXP35`, mais o retrato real do Passo 2 lido direto de
`xFritchx/src/yuzu/main.cpp:280–350`, `fritchii_switch_defaults.cpp` e `fritchii_occl_lean.h`:

1. **Armadilha A em `EXP35` — `CatchUpRender(MemoryInvalidate)` em todo lote de `OnCachedWrites` (`vk_rasterizer.cpp:4257`):**
   - Hoje (`mirror`), `InvalidateGPUCache` roda `1.920/s` no Ocarina (`32.35`), mas ~95% dos lotes vêm vazios (`memory
     invalidate` só alcança `R` `85/s` no FE e `96/s` no Ocarina em `10.52`). Com `collect-clean`/`collect-all`, as
     `~34.736/s` escritas limpas do FE (`~12.380/s` no Ocarina) entram nos coletores e quase todo `InvalidateGPUCache`
     fica não-vazio: chamar `CatchUpRender(MemoryInvalidate)` na entrada de `OnCachedWrites` drenaria a `GPURender` a cada
     command list, comendo o ganho (mesmo defeito que `PD2-E5-I2` corrigiu).
   - **Correção obrigatória junto ao `EXP35` (com `collect-*` ativo, ou geral):** `texture_cache.WriteMemory`,
     `pipeline_cache.InvalidateRegion` e o ramo limpo de `CachedWriteMemory` (`WriteMemory`, `buffer_cache.h:235`) não
     gravam comando Vulkan (`InnerInvalidation` em `vk_rasterizer.cpp:4080` já os roda sem `CatchUpRender`). Só o ramo
     `IsRegionGpuModified(aligned_start, aligned_end - aligned_start)` (`InlineMemoryImplementation`, `:243`) toca o
     `scheduler`: em `OnCachedWrites`, aplicar primeiro `texture_cache` e os ranges limpos de `buffer_cache` sob
     `buffer_cache.mutex`, guardar num vetor local só os ranges com `IsRegionGpuModified` na página, e **só se esse vetor
     não for vazio** soltar `buffer_cache.mutex`, chamar `CatchUpRender(MemoryInvalidate)`, retravar `buffer_cache.mutex`
     e aplicar os restantes (`apply_guard` do D1 em `gpu.cpp:215` cobre a função inteira).
2. **Armadilha B no contador do STOP de `10.54` (`55c5742`) — não usar `ForEachHeld` no acquire de semáforo:**
   - `ForEachHeld` (`gpu_dirty_memory_manager.h:396`) trava `guard` nos 6 `GPUDirtyMemoryManager`s e varre `back_buffer`
     (milhares de entradas em `grain-4`) a cada acquire (`1.109/s` no FE), criando nova contenção entre Frente, `Collect`
     da CPU e `Gather` da `GPUBack`.
   - **Correção:** testar sem trava `HasWrites(current.load(std::memory_order_acquire))` em cada manager (exato: só
     `Gather` grava `default_transform` com `mask == 0`, como `NothingCollected` em `xFritchx`
     `gpu_dirty_memory_manager.h:109`), somado a `PendingApplies() != 0`.
3. **Armadilha C em `EXP35` — amplificação de faltas de fastmem (`slow writes/s`):**
   - Pular `OnCPUWrite` adia o `UpdatePagesCachedCount(-1)` (restauração do fastmem da página) até o próximo
     `InvalidateGPUCache`, então escritas repetidas na mesma página continuam caindo em `HandleRasterizerWrite`. O
     `xFritchx` v6.2 liga junto `FRITCHII_STORE_MEMO=2` (`main.cpp:300`, memo por linha de 64 B antes de
     `ApplyOpOnPointer`). No A/B do `EXP35`, olhar `slow writes/s` na linha `Guest callbacks by core`: se saltar muito e
     comer o ganho da CPU, entra o memo de 64 B como delta curto; se já ganhar sem ele, não precisa.
4. **Passo 2 conferido contra a árvore da `GPUBack` (`9.5`) e o preset real do `xFritchx` v6.2 (`main.cpp:280–350`):**
   - Não existe função única de 300 ms na `GPUBack` (`875 ms/s` Ocarina): são ~3.000 draws/quadro (`88k/s`) espalhados em
     `BindHostGraphicsUniformBuffer` (`70 ms/s`), `DoUpdateGraphicsBuffers` (`45 ms/s`), `CaptureHandles` (`47 ms/s`),
     `Fill`+`Pack` (`36 ms/s`), `KeplerCompute` (`108 ms/s`, sendo `DispatchCompute` `63 ms/s`) e `CatchUpRender`/`Park`
     (`62–80 ms/s`).
   - O `xFritchx` v6.2 baixa a trás com **quatro cortes ativos juntos** (verificados no código):
     (a) **`FRITCHII_OCCL_LEAN=1`** (`fritchii_occl_lean.h`, regra geral de hardware sem `if` por jogo): ~75% dos draws do
         Ocarina em Kakariko (~2.570 de ~3.420/quadro) têm `zpass_pixel_count_enable=1` e máscara de cor 0; quando o
         fragmento não tem `discard`, saída de depth/sample-mask, stores nem alpha-test, usa pipeline irmão sem pixel
         shader, cortando de uma vez uniforms, storage e `CaptureHandles` do pixel stage na `GPUBack` **e** texturas +
         execução do fragment shader na `GPURender`;
     (b) **`FRITCHII_ONEF_OP_DISPATCH=7`** (`main.cpp:326`: dispatches postados na `GPURender` **vêm ligados** no v6.2;
         alvo `63–108 ms/s`);
     (c) **`EXP9=3` + `FRITCHII_BANK_FLAGGED=1` + `FRITCHII_ONEF_CB_LEAN=3`** (`fritchii_switch_defaults.cpp:29`,
         `main.cpp:288,329`: compara páginas de uniform bank só quando sinalizadas como escritas; alvo `70 ms/s`);
     (d) **`FRITCHII_ONEF_POST_FENCE=1` + `POST_FENCE_REPORT=1` + `POST_IDLE=2` + `FLUSH_E=1` + `OP_DMA=1`**
         (`main.cpp:321–330`: corta `E waited for R` em `query` `33 ms/s`, `memory flush` `28 ms/s`, `wait for idle` `8 ms/s`).
   - Ordem dos experimentos do Passo 2 (maior alavanca limpa primeiro no Ocarina): **(2a) `OCCL_LEAN`** → **(2b) uniform
     bank flagged (`EXP9`/`BANK_FLAGGED`)** → **(2c) postar `DispatchCompute` / esperas `query`+`flush`**.

### 10.57 Revisão do plano e ajuste fino do Passo 2 (Neon, 2026-11-27; sobre `5e83cad`)

Conferência de `docs/plan.md`, `inbox/reviewer.md`, `windows-pending.md`, dos logs `10.52` e do código real de
`BindHostGraphicsUniformBuffer` e `FlushRegion`:

1. **`OCCL_LEAN` já medido nos nossos logs (`10.52`, linha `Draw ends (D4)`, sensor `NoteOcclLeanCandidate` em `vk_rasterizer.cpp:3546`):**
   - **FE na praça:** `41.035 / 87.314` draws/s (**47,0%** elegíveis).
   - **Ocarina embaixo da sacada:** `29.712 / 79.577` draws/s (**37,3%** elegíveis).
   - **Ressalva:** no `xFritchx`, `FRITCHII_OCCL_LEAN` vem `default 0` (`switches.md:2838`). O experimento aqui deve
     incluir o contador de UBOs/texturas do estágio 4 realmente pulados por draw elegível, para medir se o ganho está na
     CPU (`GPUBack`/`GPURender`) ou na GPU.
2. **Retirada de `EXP9` / `BANK_FLAGGED` da fila `2b` — trocado por `UniformRangeKept` (`EXP92`) + `EXP18=4`:**
   - Verificado no código (`buffer_cache.h:1941–2045`): não temos o loop de comparação por página de `native_bank`
     (`0x10000`) que o `EXP9` otimiza no `xFritchx`. Os `70 ms/s` do nosso `BindHostGraphicsUniformBuffer` vêm do ramo
     `use_fast_buffer` (`ReadBlockUnsafe` `26,4 ms/s`, `StagingBufferPool::Request` `5,8 ms/s`) e `TouchBuffer`
     (`5,9 ms/s`).
   - O porte aplicável aqui é o reuso O(1) de slice fast-UBO (`UniformRangeKept`, `xLichx` `buffer_cache.h:2619`,
     invalidação por bitmap de página escrita, **sem** hash por draw) + `EXP18=4` (tocar LRU 1× por quadro).
3. **`ONEF_FLUSH_E` sobe para junto de `OCCL_LEAN` (antes de `OP_DISPATCH`):**
   - Em `10.52` (Ocarina), `FlushRegion` (`vk_rasterizer.cpp:3587`) chama `CatchUpRender(MemoryFlush)` `610/s`
     (**`28,2 ms/s`** na `GPUBack`). Pular `CatchUpRender` quando `!SessionGpuWrittenPages().Any(addr, size)` e sem
     imagem/query marcada em `R` (como `OneFollowerFlushClean`, `xFritchx` `vk_rasterizer.cpp:6709`) custa ~30 linhas e
     ataca `28,2 ms/s` antes do porte grande de `OP_DISPATCH` (`63–108 ms/s`).
4. **Ordem revisada do Passo 2 e critério de acúmulo:**
   - **(2a) `OCCL_LEAN`** (47% FE / 37% Ocarina) + **(2b) `ONEF_FLUSH_E`** (`28,2 ms/s` Ocarina, ~30 linhas) →
     **(2c) `UniformRangeKept` + `EXP18=4`** (`70 ms/s` Ocarina / `44 ms/s` FE) → **(2d) `OP_DISPATCH`** (`63–108 ms/s`)
     + **teste do PGO (`SL-0`)** mais cedo (única alavanca que encolhe todas as fatias da `GPUBack` de uma vez).
   - Como a `GPUBack` está pulverizada em ~8 fatias de `25–108 ms/s`, o salto de ~30 para ~18–20 ms virá da **soma** de
     cortes de 1,5–3 ms (manter ganho limpo ≥ 1,0–1,5 ms acima do ruído; apagar ~0 ms).
5. **Limpeza de caixas/docs para o planejador:**
   - `docs/inbox/reviewer.md`: remover Peça 3 (`E2-3`, apagado em `10.55`) e Peça 1 (`E2-2`, experimento `off` sem
     promoção); deixar só o delta do `D1` (ativo no padrão).
   - `docs/plan.md` (§1–§3) e `docs/windows-pending.md`: tirar referências velhas a `E2-1`, `E2-3`, A/B já rodado do
     `E2-2` e chave apagada do `D1`; alinhar §1/§2/§3 com `EXP35` → Passo 2 (`10.57`).

### 10.58 Leitura de `10.57` e limpeza das filas (planejador, 2026-11-27; sobre `405c7e3`)

- `10.57` aceito como está; o planejador conferiu o sensor `NoteOcclLeanCandidate` no código, não os números do log.
- `plan.md` reescrito na ordem de `10.57` item 4, com o critério do usuário (fica o que ganhar ≥ 1,0–1,5 ms acima do
  ruído) e o PGO liberado para quando o usuário puder (antes "por último", 2026-11-24); a regra "programa estrutural
  antes dos cortes pequenos" (2026-11-26) caiu.
- `inbox/reviewer.md` só com o delta do D1 e a evidência de `10.52`, para o revisor decidir se o D1 fecha;
  `windows-pending.md` sem o A/B do E2-2 e sem a bateria do D1 (rodados em `10.52`).
- **Leitura do EXP35 (10.59): aprovado na pré-revisão.** `OnCachedWritesCollected` segue `10.56` item 1 e só entra com
  `collect-*`; com `lock`/`mirror`, `OnCachedWrites` sai pelo caminho de antes. O contador do acquire usa `HasCollected`
  sem trava (`10.56` item 2). Desvio aceito: `collect-clean` também exclui página de lista. Conferido no branch juntado:
  `msvc-check` (base `eccf830`) 14 arquivos, 0 achados; `policy-harness` 129 casos nas 6 execuções; `stats_sites`, docs
  e índice limpos. O relato saiu como 10.57 e foi renumerado para 10.59 (10.57 e 10.58 já existiam).

### 10.59 Relato: `EXP35`, `held_write_answer=collect-clean|collect-all` (codador, 2026-11-27; `c5a55bc..`, 8 commits; sobre `c5a55bc`)

```text
Item: EXP35 (10.53 item 2, 10.54, 10.56 itens 1 a 3), experimento atrás de `held_write_answer`, padrão `mirror` (índice 1, sem mudar). Commits: `ce27d6f` política, decisão pura e recheck; `f151c55` contador do acquire e linha `Held write collect`; `106adfc` caminho sem trava e `OnCachedWritesCollected`; `d9006b0` achados do msvc-check; `8251ebc` docs; `8d13d9c` mutantes; o último commit é este relato (docs). Branch `coder/exp35`, sem push. Relato: `critical-path-study.md` 10.57.
Harnesses: policy-harness: 129 casos / 1958 asserções, seis execuções e as seleções (123 antes; 6 novos: política dos modos, decisão `lock`/`mirror`, `collect-clean`, `collect-all`, zero, recheck do espelho); back-stats-harness: 48 casos / 1283 asserções, -O2 e ASan+UBSan, ordens 11 e 12 (caso `policy-lines` com dois filhos novos, `collect-clean` e `collect-all`); list-diag-harness: completo, 138 casos (1 novo `[exp35]`, e `HasCollected` igual ao `ForEachHeld` em 6000 passos por grão), -O2, TSan, ASan+UBSan, dois grãos; gpu-written-lists-harness: 98 casos puros e 23 de ganchos (1 novo, com os cabeçalhos reais), -O2 e ASan+UBSan; stats_sites.py --check: 122 sítios, 0 problemas.
Mutações: policy-harness 17 de 17 derrubadas por asserção (12 novas `hwa-collect-*` e `hwa-any-listed-*` e 5 de `held-answer-*`, estas com o padrão do `mode >= 1`; baseline 0 de 131); back-stats 8 de 8 `collect-*` derrubadas pelo caso `policy-lines`.
msvc-check: `sh tools/msvc-check/run.sh 55c5742`: 14 arquivos, 14 verificados, 0 parciais, 0 achados (os 2 primeiros, sombra de nome e include do puller, corrigidos em `d9006b0`).
Não compilou na nuvem: `vk_rasterizer.cpp`, `puller.cpp`, `buffer_cache.h` (template), `back_thread_stats.cpp` (só pelo back-stats-harness); só o `msvc-check`.
Só o Windows confirma: o A/B (`windows-pending.md`); `[HeldWriteAnswer] held_write_answer=collect-*` uma vez no log; imagem certa; a linha `Held write collect`.
Custo esperado com `mirror`: um bool lido uma vez (`HeldCollectMode`) por escrita que o espelho não cobre, e um por `OnCachedWrites` e por acquire de semáforo; nada mais. Com `collect-*`: por escrita não coberta, duas leituras relaxadas de bitmap (`listed`, e `SessionGpuWrittenPages` no `clean`); por acquire, a trava do registro e um load por manager; por lote, a classificação por range sob `buffer_cache.mutex`. Previsto (10.53, hipótese): FE `OnCPUWrite` de ~800 para < 100 ms/s, quadro −2 a −5 ms; Ocarina −0,5 a −2 ms. Não medido. Derruba (10.53): imagem errada, travamento, regressão > 1 ms em qualquer jogo, ou FE sem queda clara de `OnCPUWrite` e sem ganho de quadro nem `1% low` nos dois modos; some a isso o contador do acquire acompanhar imagem errada (10.54).
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Conferência (1), feita antes (parada e decisão em 10.54):** toda leitura da GPU numa lista submetida depois da escrita passa por um `InvalidateGPUCache` (`gpu_thread.cpp:142` e `:169`, `fence_manager.h:191`, `gpu.cpp:492`, `vk_rasterizer.cpp` das leituras de lista, `maxwell_3d.cpp:611`, `puller.cpp` `MemOpB`); não passa a leitura dentro de uma lista já em execução sem fence nem release no meio. Janela declarada (relaxado, `AGENTS.md` 4.1), no código (`held_write_answer.h`, `vk_rasterizer.cpp`), em `env-switches.md` e na nota dos modos: página limpa escrita no meio de uma lista só é vista pela GPU no próximo `InvalidateGPUCache`.
- **Conferência (2), D1:** a escrita coletada vai ao mesmo `Collect` (`core/memory.cpp`) que a segurada; `ForEachHeld` a vê e, depois do `Gather`, `PendingApplies` cobre até os caches aplicarem (`buffer_cache.h:642–685`).
- **Decisão (`vk_rasterizer.cpp`):** em `QueryHeldWriteMirror`, depois do espelho dizer não, `HeldWriteCollects` (`buffer_cache_base.h`) chama `CollectsWithoutLock` (`held_write_answer.h`, puro): `collect-all` coleta o que não for página de lista; `collect-clean`, o que também não tem bit de `SessionGpuWrittenPages`, e só com `gpu_written_lists` ligado; endereço ou tamanho 0 nunca. Registra com `NoteCollected` (mesmo `PendingHeldAnswers`, recheck de `listed` de LW-B1 intacto).
- **Desvio do desenho:** o `collect-clean` também exige não ser página de lista (`listed`, uma leitura relaxada a mais) além do bit de `SessionGpuWrittenPages`: com o recheck basta, mas é mais conservador e um caso de lista sem bit ficaria na trava.
- **Armadilha A (10.56 item 1), só com `collect-*`:** `OnCachedWritesCollected` aplica `texture_cache`, os ranges de buffer que não gravam comando (`CachedWriteRecordsCommand`: registrado e página GPU-modificada) e só então, se algum range foi guardado, solta a trava, chama `CatchUpRender(MemoryInvalidate)`, retrava e aplica os guardados (cada `CachedWriteMemory` reavalia). O `pipeline_cache` fica por último como antes. Com `lock`/`mirror` o `OnCachedWrites` é o de antes, sem mudança. Contadores na linha: lotes aplicados sem e com `CatchUpRender` por segundo. Não fechou por mudança de contrato: nada além do que 10.56 descreve.
- **Armadilha B (10.56 item 2):** o acquire de semáforo (`puller.cpp`, `ProcessSemaphoreAcquire`) conta, só com `collect-*` (um bool lido uma vez), os acquires e os que acham escrita coletada não aplicada: `PendingApplies() != 0` ou algum manager com `HasCollected()` (um `load` acquire de `current`, sem trava; método `const` novo, caso puro `[exp35]`), nunca `ForEachHeld`. Pela trava do registro (um mutex, sem disputa fora de abertura e fim de sessão).
- **Armadilha C (10.56 item 3, só observação):** pular o `OnCPUWrite` adia o `UpdatePagesCachedCount(-1)` da página até o próximo `InvalidateGPUCache`; no A/B ler `slow writes/s` em `Guest callbacks by core`. Se saltar e comer o ganho, entra o memo de 64 B (`STORE_MEMO=2` do `xFritchx`) como delta curto; se ganhar sem ele, não.
- **O que ficou sem trava e por quê (experimento):** `listed` e `SessionGpuWrittenPages` lidos relaxados na decisão (página que vira lista depois é coberta pelo recheck de `CompleteHeldAnswers`; página que ganha bit de GPU depois só atrasa a aplicação, como a segurada); `HasCollected` e `PendingApplies` são contadores de observação, não de decisão.
- **Reaproveitado:** `HeldWriteMirror`/`PendingHeldAnswers`/`CompleteHeldAnswers`, `SessionGpuWrittenPages`, `OnCachedWrites`/`CachedWriteMemory`, o caso de LW-B1 do `cache_hooks.cpp`, o caso `policy-lines` do back-stats-harness.
- **Não rodou:** build integrado e jogo (nuvem não roda); mutante do caso novo de `cache_hooks.cpp` (o recheck é derrubado pelo mutante `hwa-collect-not-rechecked` do policy-harness); `mutants.py` e `hooks_mutants.py` do gpu-written-lists-harness inteiros.

### 10.60 Pedido curto: `ONEF_FLUSH_E` como experimento `flush_clean_on_e` (planejador, 2026-11-27; sobre `7c932b6`)

Item 2 de `plan.md`, metade pequena; experimento (`AGENTS.md` 4.1), sem rodada de desenho. O `OCCL_LEAN` segue com o Neon.

- **Referência:** `xFritchx` `RasterizerVulkan::OneFollowerFlushClean` e o começo de `FlushRegion`/`MustFlushRegion`
  (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:6709–6747`, `:6870`; clone em `/home/user/xfritchx`). E responde
  sozinho a um flush limpo: metade de buffer limpa se nenhuma página foi escrita pela GPU; de query, se nenhum report
  marcado; de textura, só com R alcançado e o filtro de páginas sem imagem.
- **Aqui:** `RasterizerVulkan::FlushRegion` (`vk_rasterizer.cpp:3575`) chama `CatchUpRender(MemoryFlush)` antes de tudo:
  610/s e 28,2 ms/s no Ocarina (`10.52`). Política `flush_clean_on_e=off|on`, padrão `off`; com `on`, o teste limpo vem
  antes do `CatchUpRender`, em `FlushRegion` e `MustFlushRegion`.
- **Armadilha (checagem de 2 minutos, `roles/planner.md` 2):** o lado de textura do draw e as queries rodam em R
  (`PlayDraw`), como na referência; com `TextureCache` no `which`, só se pula com R alcançado. Se a maioria dos flushes
  pede textura com R atrasado, o ganho some. O experimento conta os flushes por resultado: pulados, presos na metade de
  buffer, de query, de textura com R atrasado, de textura com página de imagem.
- **Conferir antes do código, com `arquivo:linha`:** quem marca `SessionGpuWrittenPages` e quando (tem de ser E, antes
  do pacote que grava a página; se for R, STOP); qual filtro de páginas de imagem e de reports existe aqui e quem o
  escreve.
- **Grandeza e faixa:** `memory flush` em `E waited for R` no Ocarina, 28,2 ms/s; previsto −10 a −25 ms/s, ~0,3 a 0,8 ms
  por quadro. **Derruba:** imagem errada, leitura de dado velho (`trap-early-check` com diferença), ou queda < 5 ms/s.

### 10.61 Relato: A/B do `EXP35` (`held_write_answer=mirror|collect-clean|collect-all`) no FE e no Ocarina (testador, 2026-11-27; build `7c932b65`)

```text
Item: EXP35 (10.53 item 2, 10.54, 10.59), A/B de três braços; build `7c932b65` (dev), perfil `medio`, mesma sessão. Ocarina embaixo da sacada, uma partida por braço (19:45–19:50); FE na praça, duas rodadas alternadas (mir, cc, ca | ca, cc, mir; 19:50–20:00). Janela: `quit` − 36 a − 6, `perf_report --from/--to`; médias das linhas de relatório na mesma janela.
Logs: zip `cdabbb4` no branch `logs`.
Parei por: fim da rodada.
```

| Jogo, braço | Quadro médio / mediana / p95 (ms) | `1% low` (FPS) | `>40 ms` (/min) | `OnCPUWrite` (n/s; espera ms/s) | `slow writes/s` (soma dos núcleos) | Coletadas sem trava/s | Lotes sem / com `CatchUpRender`/s | Imagem |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Ocarina `mirror` | 31,8 / 30,9 / 38,0 | 23,8 | 22 | 24 338; 118,7 | 0,82 M | — | — | certa |
| Ocarina `collect-clean` | 31,9 / 30,8 / 37,8 | 24,2 | 24 | 13 937; 20,3 | 1,90 M | 1,10 M | 784 / 337 | certa |
| Ocarina `collect-all` | 32,4 / 31,3 / 38,8 | 23,7 | 40 | 3 106; 5,1 | 1,87 M | 1,09 M | 715 / 318 | certa |
| FE `mirror` (r1 / r2) | 38,0 / 37,8 (med 37,3 / 37,2) | 17,8 / 19,3 | 392 / 430 | 65 311 / 67 103; 847 / 859 | 1,19 M / 1,20 M | — | — | certa |
| FE `collect-clean` (r1 / r2) | 43,7 / 43,8 (med 43,4 / 43,3) | 19,7 / 18,5 | 1365 / 1365 | 10 005 / 9 878; 3,6 / 3,8 | 10,41 M / 10,38 M | 9,62 M / 9,59 M | 853 / 235; 877 / 202 | certa |
| FE `collect-all` (r1 / r2) | 43,9 / 43,8 (med 43,5 / 43,5) | 19,7 / 20,3 | 1371 / 1368 | 0 / 0; 0 / 0 | 10,42 M / 10,38 M | 9,64 M / 9,61 M | 851 / 185; 847 / 238 | certa |

- **FE:** com os dois `collect-*`, o quadro sobe ~6 ms (37,9 → 43,8 ms, média das rodadas), e a mediana vai a ~43,4 ms, quase todo quadro acima de 40 ms (`>40 ms/min` de ~410 a ~1365). A espera do `OnCPUWrite` cai como previsto (de ~850 ms/s para 3,7 ms/s no `collect-clean` e 0 no `collect-all`). Na mesma janela, `slow writes/s` vai de 1,2 M para 10,4 M (×8,7); `back` cai de ~70 % para ~61 %, `render` de ~28 % para ~24 %. Ruído entre as rodadas: ≤ 0,2 ms de quadro em cada braço.
- **Ocarina:** sem diferença de quadro na janela de uma partida (31,8 / 31,9 / 32,4 ms); a espera do `OnCPUWrite` cai de 119 para 20 e 5 ms/s; `slow writes/s` de 0,82 M para ~1,9 M (×2,3). `collect-all` com `>40 ms/min` 40 contra 22 a 24 (uma partida só; não separado do ruído).
- **Linha `Held write collect`:** `semaphore acquires` 0/s e `with a collected write not applied` 0/s nos 7 braços `collect-*`, em todas as janelas lidas (não vi acquire de semáforo nenhum nos dois jogos).
- **Conferências:** `[HeldWriteAnswer] held_write_answer=collect-*` uma vez em cada log `collect-*`; `the mirror said held` 0; `[SessionLifecycle]` `refused_remaps=0`, `violations=0` nos 9 logs; nenhuma linha de validação (camada não ligada). **Limpeza de 10.55:** nenhuma linha `[E2DrawPath]`, `[E2BufferHandoff]` nem `[D1] EDEN_D1_TICKFRAME_INVALIDATE`, e nenhum `e2_draw_path=` nem `e2_buffer_handoff=` em nenhum dos 9 logs.
- **Imagem:** certa nos 9 braços, a olho no print da rota (`step-09.png` no Ocarina, `step-01.png` no FE); nenhum travamento.
- **Hipótese (não medida):** é a Armadilha C de 10.56 item 3. O salto de `slow writes/s` acompanha a queda de `OnCPUWrite` e come o ganho no FE.
- **Não rodou:** a linha `Held write answers (11.3…)` (só no nível `Full`, fora do `medio`); Bananza e Pokopia; segunda partida do Ocarina por braço; perfil de CPU e ETL (com o usuário).
- **Logs:** zip `cdabbb4` no branch `logs`.

### 10.62 Leitura de `10.61`: o EXP35 sem o memo de escrita perde no FE (planejador, 2026-11-27; logs `cdabbb4`)

- **Veredito: os dois modos `collect-*` reprovam como estão.** FE +5,9 ms (37,9 → 43,8 ms, ruído ≤ 0,2 ms, duas
  rodadas), `>40 ms/min` de ~410 para ~1365; Ocarina sem diferença numa partida. Previsto −2 a −5 ms no FE: errado.
- **O mecanismo previsto aconteceu, e o custo apareceu ao lado:** a espera do `OnCPUWrite` caiu de ~850 para 0–4 ms/s no
  FE (de 119 para 5–20 no Ocarina), mas `slow writes/s` subiu de 1,2 M para 10,4 M no FE (×8,7) e de 0,82 para 1,9 M no
  Ocarina. É a armadilha C de `10.56` item 3: sem o `OnCPUWrite`, a página não volta ao fastmem até o próximo
  `InvalidateGPUCache`, e cada escrita repetida cai no caminho lento (hipótese do mecanismo, com a correlação medida).
- **No Ocarina o `OnCPUWrite` não estava no caminho crítico:** −114 ms/s de espera sem mudar o quadro.
- **Sem acquire de semáforo nos dois jogos** (`semaphore acquires` 0/s): a janela declarada em 10.54 não apareceu.
- **Decisão (anti-pingue-pongue, `roles/planner.md` 2: um delta):** um delta só, desenhado pelo Neon, que ataque o custo
  das escritas lentas: o memo de 64 B por núcleo do `xFritchx` (`FRITCHII_STORE_MEMO=2`, `src/common/fritchii_page_flags.h`
  `g_store_memo_epoch`, `src/core/memory.cpp` ~1169, ligado no preset `src/yuzu/main.cpp:300`) ou devolver a página ao
  fastmem na coleta, o que for mais barato e exato. Derruba: o FE com `collect-*` não ficar ≥ 1,0 ms abaixo do `mirror`
  na mesma sessão; aí os dois modos saem no commit seguinte.

### 10.63 Relato: `flush_clean_on_e=off|on`, `ONEF_FLUSH_E` como experimento (codador, 2026-11-27; `54c38eb..5aa07d8` e docs; pedido em 10.60)

```text
Item: `flush_clean_on_e` (10.60), experimento atrás de política, padrão `off`. Commits: `54c38eb..5aa07d8` (3 de código e ferramenta) mais o de docs. Relato: `critical-path-study.md` 10.63.
Harnesses: policy-harness: 135 casos puros / 2934 asserções, seis execuções e as seleções (6 novos: 5 de `flush_clean_on_e.cpp`, 1 de política; 137 isolados nos mutantes); back-stats-harness: 48 casos / 1283 asserções (-O2 e ASan+UBSan, seeds 11 e 12; compila `back_thread_stats.cpp` com a linha nova); stats-sites: 122 sítios, 0 problemas.
Mutações: policy-harness 29 de 29 `fce-*` derrubadas por asserção (6 de registro e projeção, 23 da decisão, dos contadores e da linha); controle 0 de 137 e controles do executor passaram.
msvc-check: `sh tools/msvc-check/run.sh ac05380` e `54c38eb`: 9 arquivos, 9 verificados, 0 parciais, 0 achados.
Não compilou na nuvem: nenhum arquivo ficou `not checked`; `vk_rasterizer.cpp` e `back_thread_stats.cpp` só passam pelo `msvc-check` (sintaxe) e, o segundo, pelo back-stats-harness; não há build integrado nem jogo.
Só o Windows confirma: imagem certa e sem dado velho (`native_read_back=trap-early-check`, sem diferença), a grandeza (`windows-pending.md`), `[FlushCleanOnE]` uma vez e a linha `Flush clean on E`.
Custo esperado com `off`: uma comparação de um enum membro em `FlushRegion` e em `MustFlushRegion`; no registro de cada report, um teste de ponteiro nulo (`report_pages`) sob a trava que já existe; uma comparação de política por janela de estatística. Nada mais por draw, report ou dispatch. Com `on`: por flush testado, até três leituras de bitmap (`SessionGpuWrittenPages::Any` faz um `fetch_or(0)` por palavra) e, por report registrado, uma marca de 16 bytes no filtro novo (512 KiB, alocado só com `on`); a medida é o A/B.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Conferência (10.60), quem marca `SessionGpuWrittenPages` e quando (verificado, código):** o único escritor é
  `GpuWrittenRegistry::NoteWrite` (`gpu_written_registry.h:60`), chamado por `BufferCache::NoteGpuWrite`
  (`buffer_cache.h:3007`, sai se `gpu_written_lists` for `off`) de `MarkWrittenBuffer` (`buffer_cache.h:2983`, que o
  `UpdateGraphicsBuffers`, `UpdateComputeBuffers` e `ObtainBuffer` chamam: `:1147`, `:2325`, `:2417`, `:2455`, `:2571`,
  `:3692`) e da DMA (`buffer_cache.h:1064`). O lado de buffer do draw roda em E: `TryPostDraw` abre a metade de E
  (`vk_rasterizer.cpp:2053`, `Phase::EHalf`) e `vk_graphics_pipeline.cpp:1754` faz `run_buffer` valer nas fases `EHalf` e
  `Whole`, nunca em `RHalf`; o pacote só sai depois (`vk_rasterizer.cpp:2213`), então a marca vem antes do pacote que grava a
  página. Dispatch e DMA rodam em E depois de `CatchUpRender(DispatchCompute)` (`vk_rasterizer.cpp:3296`). R marca só num
  draw emprestado, com E parado. Os bits são pegajosos na sessão (`gpu_written_pages.h:8`, limpos em `core.cpp:371`). Não
  houve STOP.
- **Conferência (10.60), filtros de imagem e de report (verificado, código):** imagem, `RenderPages::Marks::AnyImage`
  (`render_pages.h:46`), escrita por R no registro (`ImageRegistered`, `texture_cache.h:3073`, em qualquer thread): por isso a
  metade de textura só pula com `HasUnplayedWork()` falso (nenhum pacote nem operação carregada por tocar). Report, E já
  marcava os postados (`Marks::MarkQuery`, `vk_rasterizer.cpp:2509` e `:4626`), mas o report que E registra direto
  (`Query` e `QueryAtDevice` depois do `CatchUpRender`) não: então a metade de query usaria um filtro furado.
  **Criado:** `QueryCacheBase::EnableReportPages` e `AnyReportPage` (`query_cache_base.h`), marca de 16 bytes no registro
  (`query_cache.h`, junto do `quiet->Arm`, sob `cache_mutex`); só existe com `on`. O `QuietPages` não serve (bit pode estar
  limpo por página nunca classificada, e é do invalidar, não do flush).
- **Desvio da referência:** o `OneFollowerFlushClean` do `xFritchx` usa o filtro de report do cache de queries, aqui
  inexistente (criado). Em `MustFlushRegion` a metade de query não é pedida e a de textura só com a parte `TextureFlush`,
  porque a resposta original não olha para elas: pede-se só o que o caminho de antes olharia, sem pular menos.
- **Lacunas decididas (experimento, 4.1):**
  - Só em E (`OnLender() && !OnRender()`); R e as outras threads seguem o caminho de antes e contam `other_thread`.
  - Endereço ou tamanho 0, `off` e nenhuma metade pedida: caminho de antes, sem contar.
  - Exige `gpu_written_lists=cut|indirect` (os bits são dele) e `render_thread=on`; senão `[FlushCleanOnE] ... is inactive`.
  - Segmento de imagem esparsa fora de `cpu_addr` não está nas marcas de imagem (`RegisterImage` marca só `cpu_addr` e
    tamanho): resíduo teórico, sem caso em jogo, deixa declarada.
  - A ordem de teste é buffer, query, textura; o motivo contado é o primeiro que prende; textura testa R atrasado antes de página de imagem.
- **Reaproveitado:** `SessionGpuWrittenPages` e `GpuWrittenPages` (o filtro de reports é uma segunda instância),
  `RenderPages::Marks`, `HasUnplayedWork`, o modelo de política `e2_samples_budget` (entrada, projeção, linha, caso de
  política), o `policy-harness` e seu `mutants.py`.
- **Previsto X (10.60):** `memory flush` em `E waited for R` de 28,2 ms/s no Ocarina para −10 a −25 ms/s (~0,3 a 0,8 ms por
  quadro), conforme a fração de flushes que pedem textura com R atrasado (os contadores dizem). **Derruba:** imagem errada,
  dado velho (`trap-early-check` com diferença) ou queda < 5 ms/s.
- **Não rodou:** build integrado, jogo e A/B (nuvem não roda); `frame-stats-harness` e `gpu-written-lists-harness` (o código
  tocado não entra neles); mutante da fiação em `vk_rasterizer.cpp` (nenhum harness a cobre; a cobre só a medida e o
  `trap-early-check`).

### 10.64 Leitura de `10.63` (`flush_clean_on_e`) e a rodada seguinte (planejador, 2026-11-27; sobre `b4f935e`)

- **Aprovado na pré-revisão.** A marca de `SessionGpuWrittenPages` é de E antes do pacote (`10.63`, com `arquivo:linha`);
  a metade de textura só pula com R sem trabalho pendente, como na referência; o filtro novo de páginas de report só é
  alocado com `on`. Conferido no `dev`: `msvc-check` (base `54c38eb`) 9 arquivos, 0 achados; `stats_sites`, docs e
  índice limpos. A fiação no rasterizador não tem caso (não compila na nuvem): o `trap-early-check` da rodada cobre.
- **Rodada do testador já pode rodar** (`handoff-tester.md` 1): `off` contra `on`, sem esperar o delta do EXP35.

### 10.65 Desenhos curtos: delta único do EXP35 (`10.62`), `OCCL_LEAN` (`plan.md` item 2) e ressalvas de `flush_clean_on_e` / `OP_DISPATCH` (Neon, 2026-11-27; sobre `2183e94`)

#### 10.65.1 Delta único do `EXP35` (`10.62`): memo de página limpa + `CollectPage` + `LW-B1` sem ping-pong MESI

Classe: **desempenho — experimento** (delta único sobre `held_write_answer=collect-clean|collect-all`, mantendo `mirror`
como padrão intacto; `AGENTS.md` 4.1).

- **Por que NÃO "devolver a página ao fastmem na coleta" (rejeitada):** `DeviceMemoryManager::UpdatePagesCachedCountNoLock`
  (`device_memory_manager.inc:657–702`) só chama `MarkRegionCaching(..., true)` quando `count == 1 && delta > 0`. Tirar a
  proteção com `cached_pages >= 1` deixaria a página desprotegida em transições `1 → 2`, em `MarkRegionAsGpuModified` ou em
  `ListPages` (nenhum deles chama `UpdatePagesCachedCount(+1)`), gerando corrupção silenciosa; fechar exigiria um novo
  bitmap sob `counter_guard` em quatro subsistemas além de `VirtualProtect` + TLB shootdown em ~55k páginas/s a partir de
  quatro núcleos simultâneos.
- **Por que NÃO portar literal o `FRITCHII_STORE_MEMO=2` de 64 B (`xFritchx` `memory.cpp:1169`):** no `xFritchx`,
  `GPUDirtyMemoryManager` usa grão de 64 B; aqui o padrão é **`grain-4`** (`gpu_dirty_memory_manager.h:83`, 4 B por bit,
  128 B por transformação). Pular `Collect` num segundo store dentro dos 64 B em página GPU-modificada perderia bits de 4 B
  e quebraria `D1`/`T4.1`. Além disso, em `10.61` (`cdabbb4`), as `9,62 M/s` de escritas coletadas no FE somaram quatro
  custos empilhados: (a) segundo walk da `page_table` em `HandleRasterizerWrite` (`memory.cpp:937`); (b) chamada virtual
  `QueryHeldWriteMirror` + 3 walks de bitmap por store; (c) `Collect(grain-4)` trocando `guard` a cada 128 B (32 entradas
  por página de 4 KiB aplicadas uma a uma em `OnCachedWritesCollected`); e (d) **`GpuWrittenPages::AnySynchronized`
  (`gpu_written_pages.h:150`) executando `fetch_or(0, acq_rel)` (`LOCK OR`) nas mesmas linhas de cache de 64 B de `listed`
  nos 4 núcleos do jogo ao mesmo tempo (9,6 M/s de RFO / ping-pong MESI)**.
- **Quatro peças cirúrgicas:**
  1. **`host_ptr` sem 2º walk da `page_table` (sempre ligado, exato):** em `Memory::Impl::GetPointerImpl`
     (`src/core/memory.cpp:746–748`), passar `host_ptr` ao callback `on_rasterizer` (`if constexpr (std::invocable<F2, u8*>)`)
     nos chamadores `Write<T>`, `WriteExclusive<T>` e `WriteExclusive128` (`:813–864`); `HandleRasterizerWrite` recebe
     `const u8* host_ptr = nullptr` e evita chamar `GetPointerImpl` uma segunda vez (`:937`) quando `host_ptr != nullptr`.
  2. **`LW-B1` sem ping-pong MESI em `listed` (sempre ligado, exato):** em `HeldWriteMirror::ListPages`
     (`src/video_core/buffer_cache/held_write_mirror.h:70`), trocar `acq_rel` por `std::memory_order_seq_cst`; em
     `GpuWrittenPages::AnySynchronized` (`src/video_core/gpu_written_pages.h:133–156`), emitir **uma**
     `std::atomic_thread_fence(std::memory_order_seq_cst)` seguida de `words[...].load(std::memory_order_acquire)` (em
     `HeldWriteMirror::CompleteHeldAnswers`, um único fence antes do loop das até 4 faixas, consultando `AnyAcquire`).
     Equivalência exata em C++20 `seq_cst` (ordem total entre o RMW `seq_cst` de `ListPages` e o fence `seq_cst` após o
     store), com o fence na stack privada de cada núcleo e `listed` em estado compartilhado `S` no L1.
  3. **`GPUDirtyMemoryManager::CollectPage` + `MemoEpoch` (`src/core/gpu_dirty_memory_manager.h`, só usado por `collect-*` e
     desligado sob `Diag == true`):**
     - Canal paralelo de páginas limpas de 4 KiB (`std::vector<PAddr> clean_pages_back, clean_pages_front` +
       `std::atomic<bool> has_clean_pages{false}`) sob o mesmo `guard`. `CollectPage(PAddr page_addr)` alinha a 4 KiB, empilha
       se `clean_pages_back.empty() || clean_pages_back.back() != page_addr` e grava `has_clean_pages.store(true, release)`.
     - `std::atomic<u64> memo_epoch{0}`: bits `0..15` = `in_flight`, bits `16..63` = geração. Em `GatherT`, quando há algo em
       `current` ou `has_clean_pages.load(acquire)`: `memo_epoch.fetch_add(1, acq_rel)` antes do swap, troca
       `clean_pages_back`/`front` sob `guard` (zerando `has_clean_pages`), `memo_epoch.fetch_add((u64{1} << 16) - 1, release)`
       depois do swap, entrega `(page_addr, 4096)` no `callback` e limpa `clean_pages_front`.
     - `HasCollected()` passa a `HasWrites(current.load(acquire)) || has_clean_pages.load(acquire)`; `ForEachHeld` inclui
       `clean_pages_back` sob `guard` como `(page_addr, 4096)` (contrato `D1` intacto).
     - Em `GpuWrittenRegistry::NoteWrite` (`gpu_written_registry.h:60`), somente quando `SessionGpuWrittenPages().Mark`
       realmente vira algum bit `0 → 1` (0/s em regime estável), sobe um contador atômico global `clean_memo_gpu_epoch`
       (`fetch_add(1, release)`), invalidando qualquer entrada de memo se a página receber sua primeira escrita da GPU.
  4. **`CleanPageMemo` de 4 entradas por núcleo (`src/core/memory.cpp`, só ativo com `HeldCollectMode() != CollectMode::Off`;
     `lock` e `mirror` intactos):**
     - `struct alignas(64) CleanPageMemo { struct Entry { u64 page{~u64{0}}; u64 epoch{}; u64 gpu_epoch{}; }; std::array<Entry, 4> entries{}; };`
       — um por núcleo (sem falso compartilhamento; `sys_core` já sob `sys_core_guard`).
     - Aplica-se só a stores contidos numa única página de 4 KiB (`address != 0 && size != 0 && ((address + size - 1) >> 12) == (address >> 12)`),
       com `page = address & ~4095ULL`, `slot = (page >> 12) & 3`, fora de `EDEN_LIST_DIAG`:
       - **Hit:** lê `e = gpu_dirty_managers[core].MemoEpoch()` (`acquire`) e `ge = SessionCleanMemoGpuEpoch()` (`acquire`). Se
         `(e & 0xFFFF) == 0 && entry.page == page && entry.epoch == e && entry.gpu_epoch == ge`, pula `QueryHeldWriteMirror`,
         `OnCPUWrite` e `Collect`, registra `(page, 4096)` em `PendingHeldAnswers` (sem chamada virtual, via ponteiro
         `HeldWriteMirror*` guardado em `Memory::Impl` na sessão ou método direto) para o recheck `LW-B1` após o store, conta
         `memo_hits` e retorna.
       - **Miss em página limpa coletada** (`!SessionGpuWrittenPages().Any(page, 4096) && !listed.Any(page, 4096)`, tanto em
         `collect-clean` quanto no ramo limpo de `collect-all`): lê `(e, ge)` **antes** de `CollectPage(page)`, chama
         `gpu_dirty_managers[core].CollectPage(page)` (1 faixa de 4 KiB em vez de 32 transformações `grain-4`), grava
         `{page, e, ge}` em `memo.entries[slot]` se `(e & 0xFFFF) == 0`, e registra `(page, 4096)` em `PendingHeldAnswers`.
       - **Páginas GPU-modificadas** (hits do `mirror` e ramo GPU-escrito de `collect-all`): **nunca** usam `CleanPageMemo`
         nem `CollectPage`; seguem no `Collect(address, size)` exato em `grain-4` (preservando `D1`/`T4.1`).
     - **Contadores na linha `Held write collect`:** `clean page memo hits/misses`, `clean pages collected/s` e (em
       `OnCachedWritesCollected`) `clean page became gpu-modified` (aviso limitado se > 0; esperado 0).
- **Verificação na nuvem (`AGENTS.md` 6):** (a) `list-diag-harness` (`-O2`, TSan, ASan+UBSan): `CollectPage`, `MemoEpoch`
  (invalidação por `Gather`, `in_flight != 0`, `clean_memo_gpu_epoch`), `HasCollected` e `ForEachHeld`; (b)
  `gpu-written-lists-harness`: `AnySynchronized` com `seq_cst` fence + `load(acquire)` contra `ListPages` `seq_cst`; (c)
  `policy-harness` + mutantes dedicados + `back-stats-harness` + `msvc-check` (0 achados).
- **Ressalva e critério de queda (`10.62`, `draw-path-plan.md` 32.116):** o delta remove o ping-pong MESI, o 2º walk, o
  `QueryHeldWriteMirror` e os swaps de `grain-4`, mas **não** elimina os traps de fastmem nem o salto de `slow reads` /
  `Cache locks: other` (a página segue `RasterizerCachedMemory` até `InvalidateGPUCache`). **Grandeza:** quadro e `game` do
  FE (`10.61` `mirror` 37,9 ms). **Previsto (hipótese):** só ganha ≥ 1,0 ms no FE se liberar `CPUCore_3`/`0` cortar parte dos
  `120 ms/s` de espera da Frente/Trás (`9.5`) acima do custo residual dos traps. **Derruba (`10.62`):** FE com `collect-*`
  não ficar **≥ 1,0 ms abaixo de `mirror`** na mesma sessão, imagem errada ou regressão > 1 ms no Ocarina → **apagar
  `collect-clean`, `collect-all`, `CleanPageMemo` e `CollectPage` no commit seguinte** (mantendo só as Peças 1 e 2, exatas e
  sempre ligadas, caso não regridam `mirror`).

#### 10.65.2 Desenho curto de `OCCL_LEAN` (`plan.md` item 2, política `occl_lean=off|dry|verify|on`, padrão `off`)

Classe: **desempenho — experimento** (`AGENTS.md` 4.1). Referência: `xFritchx` `fritchii_occl_lean.h` e
`vk_pipeline_cache.cpp:3518–3710, 4184–4228` (lá ficou `default 0`; aqui o sensor `NoteOcclLeanCandidate` em `10.52` já
mediu **47,0% dos draws do FE e 37,3% do Ocarina** elegíveis, mas ainda falta contar quantos recursos do estágio 4 esses
draws realmente ligam).

- **Política (`src/core/policy_registry.h`):** `occl_lean=off|dry|verify|on`, padrão `off` (lida uma vez na criação de
  `RasterizerVulkan`, log `[OcclLean] occl_lean=...` quando != `off`). Com `off`: caminho atual 100% intacto (um teste de
  enum em `TryPostDraw`, zero irmão traduzido).
- **Header puro (`src/video_core/occl_lean.h`):**
  - `enum class Mode : u8 { Off, Dry, Verify, On }` e
    `enum class PipelineClass : u8 { Lean, NoPixel, Mesh, KeyState, Discards, DepthOrMask, Stores, VertexDiffers, Failed, Count }`.
  - **`ClassifyRegs(regs)` (puro):** testa escrita de cor pelas **duas leituras** — índice direto `rt[i]` (`0..7`) com
    `color_mask[common ? 0 : i]` **e** slot mapeado `rt_control.Map(slot)` (`0..min(rt_control.count, 8)`), aceitando só
    quando ambas dão zero escrita de cor; `zpass_pixel_count_enable` é contado à parte (`counting`, **não** exigido para
    aplicar: cobre oclusão, shadow map e depth pre-pass); recusa (`regs_refused`) se `alpha_to_coverage != 0` ou
    `alpha_test_enabled != 0 && alpha_test_func != Always_GL && alpha_test_func != Always_D3D`.
  - **`ClassifyPipeline(...)` (puro):** recusa se `unique_hashes[5] == 0` (`NoPixel`), `is_mesh_pipeline` (`Mesh`),
    `alpha_test_func != Always_GL || attachment0_dual_source_blend != 0` (`KeyState`), `uses_demote_to_helper_invocation`
    (`Discards`), `stores_frag_depth || stores_sample_mask` (`DepthOrMask`), ou qualquer escrita/atômico de fragmento
    (`stores_global_memory`, `uses_typeless_image_writes`, `uses_global_atomics`, `uses_atomic_*`,
    `uses_shared/global_increment/decrement`, `uses_int64_bit_atomics`, `uses_atomic_image_u32`, ou qualquer entrada em
    `storage_buffers_descriptors`/`image_descriptors`/`image_buffer_descriptors` com `is_written == true`). **Diferença
    deliberada frente ao sensor conservador `fragment_occl_lean_eligible` (`vk_graphics_pipeline.cpp:418`):** SSBO ou imagem
    **somente leitura** no estágio 4 é aceito como `Lean` (é exatamente onde há ganho real de CPU na `GPUBack`/`GPURender`).
  - **`VertexSideSame(...)` (puro):** compara `full` e `sibling` em `HasDynamicVertexInput`, `HasTexelBuffers`,
    `UsesSplitBody`, `UsesDescriptorBuffer`, `IsMeshPipeline` e, para cada estágio `0..3`: `enabled_uniform_buffer_masks`,
    `uniform_buffer_sizes`, `constant_buffer_mask`, `storage_buffers_descriptors` (`cbuf_index`, `cbuf_offset`, `is_written`,
    `indirect_offset`), `texture_descriptors` (`cbuf_index`, `cbuf_offset`, `count`, `index_program`, `type`), contagens de
    `image`/`texture_buffer`/`image_buffer_descriptors` e `index_programs` (`shader_info.h:449`). Divergência marca `full`
    como `VertexDiffers` para a sessão, loga aviso limitado e mantém `full`.
- **Integração em `GraphicsPipeline`, `PipelineCache` e `RasterizerVulkan` (somente E, sem tocar no cache em disco):**
  - `GraphicsPipeline` (`vk_graphics_pipeline.h`): getters `const` (`Key()`, `StageInfos()`, `EnabledUniformBufferMasks()`,
    `UniformBufferSizes()`, `UsesDescriptorBuffer()`) + dois campos de uso exclusivo de E (`u8 occl_class{0}`,
    `GraphicsPipeline* occl_sibling{nullptr}`). Vida segura verificada: `graphics_cache` (`vk_pipeline_cache.cpp:948, 1166,
    1669`) nunca faz `erase`/`clear` durante a sessão.
  - `PipelineCache::OcclLeanPipeline(GraphicsPipeline* full, const Maxwell3D::Regs& regs, Mode mode, u64 frame_tick)`:
    1. Classifica `regs` e `full` (`occl_class` calculado 1×). Se `Lean`: acumula os **recursos reais do estágio 4 em `full`**
       (`std::popcount(full->EnabledUniformBufferMasks()[4])`, `NumDescriptors(frag.texture_descriptors) +
       NumDescriptors(frag.image_descriptors)`, `frag.storage_buffers_descriptors.size()`, `frag.index_programs.size()`).
    2. Em `dry`: retorna `full` sem traduzir irmão.
    3. Em `verify` / `on`: busca `key = full->Key()` com `key.unique_hashes[5] = 0` em `graphics_cache` (`found++`); se não
       existir, só traduz quando `graphics_key.unique_hashes == full->Key().unique_hashes` e `occl_made_frame != frame_tick`
       (**no máximo 1 tradução de irmão por quadro** em E), por uma sobrecarga interna `CreateGraphicsPipelineNoDisk(key)`
       (mesmo corpo de `CreateGraphicsPipeline()` em `:1502`, porém **sem** `SerializeGraphicsPipeline` nem
       `QueueVulkanPipelineCacheFlush()`, com `build_in_parallel = true` e `try/catch` marcando `Failed` em erro), e insere
       em `graphics_cache`.
    4. Na primeira associação `full->occl_sibling`, roda `VertexSideSame(*full, *sibling)` (`compared++`/`differ++`).
    5. Enquanto `!sibling->IsBuilt()`: conta `not_ready++` e retorna `full` (zero espera!). Em `verify`: `ready_unused++` e
       retorna `full`. Em `on`: `drawn_lean++` e retorna `sibling`.
  - **Gancho exato em `RasterizerVulkan::TryPostDraw` (`vk_rasterizer.cpp:1949–1960`):**
    - Logo após `GraphicsPipeline* pipeline = pipeline_cache.CurrentGraphicsPipeline();` (`:1949`) e `lookup->pipeline = pipeline;`
      (`:1950`, preservando `full` caso o draw caia em `LendDraw`), se `occl_lean_mode != Mode::Off && pipeline != nullptr &&
      pipeline->IsBuilt()`, executa `pipeline = pipeline_cache.OcclLeanPipeline(pipeline, maxwell3d->regs, occl_lean_mode,
      occl_frame_tick);` (`occl_frame_tick` incrementado em `TickFrame()`).
    - **Não** altera `PipelineCache::current_pipeline` nem `graphics_key` (o atalho `PipelineKeyReuse` segue intacto). Como
      roda **antes** de `CaptureHandles` (`:1956`), `NumDescriptorEntries` (`:1988`), `SetEngine` (`:2052`) e `Configure`
      (`:2053`), o irmão pula o estágio 4 inteiro em `CaptureHandles`, `EHalf`, `RHalf` e na GPU.
- **Linha de relatório (`back_thread_stats.cpp`, quando `BackStats::Enabled()` e `occl_lean != off`):**
  `Occlusion lean (occl_lean=...)`: `draws/s`, `colour_off/s`, `counting/s`, `regs_refused/s`, `lean/s`, **médias do estágio 4
  por draw `lean` (`pixel UBOs`, `textures`, `storage`, `index_programs`)**, recusas por classe, `drawn_lean/s`, `not_ready/s`,
  `ready_unused/s`, `siblings made/found/failed`, `vertex compared/differ`.
- **Verificação na nuvem (`AGENTS.md` 6):** casos puros em `policy-harness` (`occl_lean` no registro, `ClassifyRegs` com
  ambas leituras de `rt`/`rt_control`, `alpha_to_coverage` e `alpha_test`, `ClassifyPipeline` cobrindo todas as classes
  incluindo SSBO/imagem somente-leitura vs `is_written`, `VertexSideSame` para cada divergência nos estágios `0..3`, linha de
  relatório) + mutantes dedicados + `back-stats-harness` + `msvc-check` (0 achados).
- **Grandeza, previsão e critério de queda (`draw-path-plan.md` 32.116):** **grandeza:** quadro e `GPUBack`/`GPURender`
  (`Threads:`) no Ocarina e no FE, acompanhados das médias de estágio 4 por draw `lean`. **Previsto (hipótese):** **0 a −3 ms**
  (condicionado ao que o estágio 4 realmente vincula nos `37%`/`47%` elegíveis; se `pixel UBOs/textures/storage ≈ 0`, o ganho
  fica só na GPU e não move `GPUBack`). **Derruba:** qualquer erro de imagem (oclusão, sombras, profundidade), `differ > 0`
  usado, crash/validação Vulkan, ou ganho < 1,0 ms no Ocarina e no FE no A/B `off` vs `on` (rodar `verify` em 1 partida de
  cada jogo antes de promover para confirmar `differ = 0` e `failed = 0`).

#### 10.65.3 Ressalvas operacionais para o planejador (`flush_clean_on_e` e `OP_DISPATCH`)

- **`flush_clean_on_e` (`10.63`, no A/B do testador):** olhar primeiro `texture_r_behind` na linha `Flush clean on E`. Como
  `Maxwell3D::ReadMacroMemory` (`maxwell_3d.cpp:366`) chama `ReadBlock` com `CacheType::All` (inclui `TextureCache`), a
  expectativa por leitura de código é quase todos os `610/s` com R atrasado caírem em `texture_r_behind` (~0% pulados; e no
  FE `memory flush` já é `0,0 ms/s` em `10.61`). Se o A/B confirmar queda < 5 ms/s, apagar direto sem gastar delta (teto
  absoluto no Ocarina é ~0,4–0,8 ms, abaixo da régua de 1,0–1,5 ms).
- **`OP_DISPATCH` (`plan.md` item 4):** no perfil `a8e735f`, ~77–79% de `ComputePipeline::Configure` é
  `BufferCache::BindHostComputeBuffers` + `BindComputeStorageBuffer` (FE: `0,68%` de `0,88%` do processo), que **fica na
  `GPUBack`** mesmo em `FRITCHII_ONEF_OP_DISPATCH=7` (`xFritchx` `switches.md:4131`). Mover só views de textura +
  `vkCmdDispatch` para `R` teria teto de ~10–15 ms/s (~0,3–0,5 ms/quadro) por ~500–600 linhas. Recomendação: retirar
  `OP_DISPATCH` do item 4 de `plan.md` e priorizar **PGO (`SL-0`)** + o item 3 (`UniformRangeKept` + `EXP18=4`) e/ou o censo
  de `GetFlushArea` (`Cache locks: other` = `271,8 ms/s` no Ocarina `10.61`, candidato a `EXP86` sem trava) depois dos A/Bs
  do delta do `EXP35` e de `OCCL_LEAN`.



### 10.66 Pré-revisão do planejador sobre `10.65` (planejador, 2026-11-28; sobre `114c63d`)

- **10.65.2 (`OCCL_LEAN`): aceito como experimento**, codador Opus, primeiro (alavanca nos dois jogos). O codador confere
  antes, com `arquivo:linha`: que o pipeline sem estágio de fragmento mantém escrita e teste de profundidade e a contagem
  de amostras da oclusão iguais aos do `full` (Vulkan sem fragment shader); e que `graphics_cache` não apaga entradas na
  sessão (o ponteiro `occl_sibling` vive tanto quanto o `full`).
- **10.65.1 (delta do EXP35): aceito**, codador Opus, depois do `OCCL_LEAN`. **[D] aceito:** o registro em
  `PendingHeldAnswers` a cada acerto do memo descarta a página igual à última registrada pelo núcleo, para não virar um
  empurrão por escrita (~9,6 M/s no FE). **[D] aceito:** as Peças 1 e 2 ficam sempre ligadas; o braço `mirror` do A/B
  já as inclui, e a leitura compara esse braço com o `mirror` de `10.61` (dias diferentes: só o que passar do ruído da
  máquina conta).
- **10.65.3: aceito.** `OP_DISPATCH` sai do item 4 de `plan.md`; entram o PGO e o censo do `GetFlushArea`. No A/B do
  `flush_clean_on_e`, se `texture_r_behind` comer os flushes, apaga-se sem delta.

### 10.67 Parecer do delta de D1-B1 sobre `ee48572c` (revisor, 2026-11-27)

**Veredito:** bloqueado para fechamento. [B] abertos: D1-B1.

- **[B] D1-B1 continua aberto.** A proteção descarta a cópia adiantada quando já sabe que há escritas recolhidas
  para aplicar. Se a sobreposição aparece depois da cópia, a alteração da GPU já foi dada como resolvida e a cópia
  sinalizada sai da comparação de integridade. Na sonda, a cópia antiga sobrescreveu os quatro bytes mais novos.
  O alerta disparou, a comparação ficou de fora e a leitura seguinte recebeu os bytes antigos sem pedir sincronização.
- **Evidência em jogo.** Os dois braços de verificação no Ocarina registraram uma cópia adiantada sinalizada cada,
  com 1.480 e 1.792 bytes de sobreposição. Nos logs completos da mesma rodada, com a política padrão de leitura,
  a partida de controle registrou quatro cópias adiantadas sinalizadas. Outro braço registrou ainda duas leituras
  sob demanda sinalizadas. São sobreposições observadas. Os logs e os prints de 10.52 não estabelecem qual valor
  venceu nessas cópias.
- **Fecha quando** um caso com valores distintos para CPU e GPU prova que o conteúdo entregue ao jogo está correto
  quando a escrita entra durante a cópia ou já foi recolhida para aplicação. Cobrir cópia adiantada e leitura sob
  demanda. Na rodada de Ocarina e FE, mostrar quais ocorrências tiveram os bytes verificados ou foram evitadas.
  Zero divergências entre as cópias restantes é insuficiente.
- **Como eu faria.** Pararia de ajustar os contadores e verificaria quem pode gravar na memória do jogo entre a última
  checagem e a publicação dos bytes. Usaria um limite de sincronização já existente para garantir essa ordem.
  Se a cópia adiantada não puder respeitar esse limite com custo aceitável, restringiria sua publicação e testaria
  o caminho sob demanda separadamente. Um alerta ou uma nova leitura depois da sobrescrita não recupera o valor perdido.
- **D1-D1 atendido.** A aplicação extra por quadro foi retirada em 10.55. Os dois braços de 10.52 tiveram uma
  sobreposição na janela do Ocarina, e o FE mostrou tempos de quadro de 36,9 e 37,0 ms. Para medir o custo da próxima
  correção, comparar com o mesmo modo de leitura e medir cauda do quadro e esperas de leitura e da GPU. A verificação
  síncrona usada nos braços D1 torna inadequada a comparação direta de seu tempo de quadro com o da partida de controle.

**Rodou:** sonda C++ otimizada com três casos, usando a decisão real de cópia e de leitura e memória modelada.
Conferi o zip da rodada 10.52. **Não rodou:** Vulkan ou nova rodada Windows.

### 10.68 Relato: `occl_lean=off|dry|verify|on`, `OCCL_LEAN` como experimento (codador, 2026-11-28; `bd1fbd3..317819d` e docs; desenho 10.65.2, decisões 10.66)

```text
Item: `occl_lean` (10.65.2), experimento atrás de política, padrão `off`. Commits: `bd1fbd3..317819d` (3 de código) mais o de ferramenta e o de docs. Relato: `critical-path-study.md` 10.67.
Harnesses: policy-harness: 143 casos puros / 3183 asserções, seis execuções e as seleções (7 novos: 6 de `occl_lean.cpp`, 1 de política); back-stats-harness: 48 casos / 1286 asserções (-O2 e ASan+UBSan, seeds 11 e 12; filho novo `occl_lean=verify` com 12 asserções); stats-sites: 122 sítios, 0 problemas; code-index e docs-check: 0 problemas.
Mutações: policy-harness 55 de 55 `ol-*` derrubadas por asserção (4 de registro e projeção, 51 do header puro; controle 0 de 145 isolados e controles do executor passaram); back-stats-harness 3 de 3 `occl-line-*` (controle 0 de 48). Os 55 `ol-*` compilaram com `-Werror` antes da bateria (`g++ -fsyntax-only` em cada um).
msvc-check: `sh tools/msvc-check/run.sh bd1fbd3`: 11 arquivos, 11 verificados, 0 parciais, 0 achados.
Não compilou na nuvem: nenhum arquivo ficou `not checked`; `vk_pipeline_cache.cpp`, `vk_rasterizer.cpp` e `vk_graphics_pipeline.*` só passam pelo `msvc-check` (sintaxe); não há build integrado nem jogo.
Só o Windows confirma: imagem certa (sombras, oclusão, profundidade), `differ = 0` e `failed = 0` em `verify`, a grandeza (`windows-pending.md`), `[OcclLean]` uma vez e a linha `Occlusion lean`.
Custo esperado com `off`: um teste de enum membro por draw postado (`TryPostDraw`), um incremento por quadro (`TickFrame`), uma comparação de política por janela de estatística; o sensor `NoteOcclLeanCandidate` lê `lookup->pipeline` (o mesmo ponteiro); `GraphicsPipeline` ganha cerca de 16 bytes (`occl_class`, `occl_sibling`, `build_failed`) e uma store relaxada no ramo de falha do build. Com `dry|verify|on`: por draw postado, `ClassifyRegs` (8 alvos, duas leituras) e até 4 stores relaxadas; por draw `Lean`, `PixelResources`; em `verify|on`, no máximo uma tradução de irmão por quadro em E (SPIR-V e módulos; o `vkCreateGraphicsPipeline` vai aos workers).
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Conferência 1 (10.66), pipeline sem estágio de fragmento (verificado, código em `317819d`; o comportamento do Vulkan,
  pela especificação, capítulos "Fragment Operations" e "Occlusion Queries"):** a chave com `unique_hashes[5] = 0` não
  traduz nem emite o pixel (`vk_pipeline_cache.cpp:1203` e `:1262`), e `MakePipeline` monta só os módulos presentes
  (`vk_graphics_pipeline.cpp:3478`): sem estágio de fragmento. Profundidade, stencil, descarte do rasterizador e amostras
  vêm da mesma chave, não do pixel (`:3230` `rasterizerDiscardEnable`, `:3299` `rasterizationSamples`, `:3302`
  `pSampleMask = nullptr`, `:3312` a `:3318` teste e escrita de profundidade e stencil); a render pass também (a mesma
  `MakeRenderPassKey(key.state)`). Sem fragment shader, os testes por fragmento e a contagem da query de oclusão rodam
  sobre a cobertura e a profundidade rasterizadas; o `full` só difere disso por discard, profundidade, máscara de amostra
  ou alpha (todos recusados: `ClassifyPipeline`, e `alpha_to_coverage`, `alpha_to_one` e alpha test em `ClassifyRegs`).
  Cor: o irmão tem `fragment_store_mask = 0xff` (`vk_graphics_pipeline.h:321`; só o pixel o zera, `.cpp:413` a `:420`), então
  a máscara de escrita é a da chave (`:3342`) e a dinâmica a dos registradores (`vk_rasterizer.cpp:5953`, `:5963`); as duas
  são 0 em todo alvo com formato, pelas duas leituras de `ClassifyRegs`; alvo sem formato não tem anexo. Fecha; não houve
  STOP.
- **Conferência 2 (10.66), vida do irmão (verificado, código):** `graphics_cache` só recebe `emplace`
  (`vk_pipeline_cache.cpp:948` na carga do disco, `:1166`, `:1644` o irmão, `:1877` a adoção) e é lido por `find` e
  `contains` (`:1084`, `:1101`, `:1116`, `:1610`, `:1819`); nenhum `erase` ou `clear`; a remoção de shaders
  (`shader_cache.cpp:481`) apaga `ShaderInfo`, não pipelines, e o `GraphicsPipeline` guarda cópias dos `Shader::Info`. O
  irmão vive tanto quanto o `full` (os dois morrem com o `PipelineCache`). Um `emplace` da adoção sobre uma chave já posta
  pelo irmão não troca a entrada; mesmo assim o irmão não é traduzido enquanto a chave está em `translating_graphics`.
- **Conferência 3 (10.66), o gancho (verificado, código):** em `TryPostDraw`, `lookup->pipeline` recebe o `full`
  (`vk_rasterizer.cpp:1978`) antes do gancho (`:1983`), que roda antes de `CaptureHandles` (`:1990`); o empréstimo reusa
  `lookup->pipeline` (`:1405`), então segue com o `full`. `OcclLeanPipeline` (`vk_pipeline_cache.cpp:1648` a `:1730`) e
  `FindOrMakeOcclSibling` (`:1606`) não escrevem `current_pipeline`, `graphics_key` nem `key_reusable` (as únicas escritas
  estão em `:666` a `:720` e `:1125` a `:1126`); só leem `graphics_key.unique_hashes` (`:1624`), e a tradução recebe a chave do
  irmão por parâmetro (`CreateGraphicsPipelineNoDisk`, `:1525`), sem trocar `graphics_key` como a referência fazia. R toca
  `slot.pipeline`, o irmão (`:2064`, `:2630`).
- **Desvios do desenho:**
  - `ClassifyRegs` recebe fatos simples (`RegsFacts`), não `Maxwell3D::Regs`: o header da Maxwell não compila no
    `policy-harness`; o adaptador `OcclRegsFacts` (`vk_pipeline_cache.cpp`) lê `rt_control` uma vez (o `Map` monta uma
    tabela por chamada).
  - `alpha_to_one` também recusa: `UpdateAlphaToOneEnable` (`vk_rasterizer.cpp:5876`) depende do pipeline mas só se suja
    pelo registrador; um irmão (sem saída de cor 0) deixaria o estado dinâmico desligado para o próximo `full`. O
    `alpha_to_coverage` já era recusado e tem o mesmo padrão (`:5856`).
  - Texel buffers e corpo dividido comparados só nos estágios 0 a 3 (`317819d`): um texture ou image buffer no pixel liga
    `HasTexelBuffers` e recusa o corpo dividido só no `full`, e contaria `differ` sem divergência de vértice. Efeito: um
    `full` com texel buffer só no pixel era emprestado (`ClassifyTwoStage`); com `on`, o irmão é postado.
  - Os contadores só crescem (E escreve com load e store relaxados) e a janela toma a diferença: o `exchange(0)` da
    referência perde incrementos que correm com a janela.
  - `BuildFailed()` novo em `GraphicsPipeline` (`build_failed` gravado antes de `is_built`): aqui não havia `Failed()`.
- **Lacunas decididas (experimento, 4.1):** só em E e só com `render_thread=on` (senão `[OcclLean] ... is inactive`); no
  máximo um irmão traduzido por quadro, só quando os registradores nomeiam os programas do `full`; chave em tradução num
  worker, irmão por construir ou orçamento gasto: `not_ready` e o `full` desenha; entrada nula no cache para a chave do
  irmão, tradução recusada ou build com falha: classe `Failed` na sessão; `differ`: `VertexDiffers` na sessão e aviso
  limitado a 8 linhas com os programas. `drawn lean` conta o irmão devolvido, mesmo que o draw seja emprestado depois.
- **Risco declarado (hipótese):** `UsesDescriptorBuffer` entra na comparação (desenho e referência), mas a escolha entre
  push descriptor, descriptor buffer e sets depende do total de descritores, pixel incluído (`pipeline_helper.h:159` a
  `:175`): num `full` com muitos descritores de pixel ela pode virar só no irmão e contar `differ` sem divergência de
  vértice. Em `verify`, um `differ > 0` se confere pela linha `[OcclLean] the pixel-less pipeline of programs ...` antes de
  derrubar.
- **Reaproveitado:** o sensor `NoteOcclLeanCandidate` e `IsFragmentOcclLeanEligible` (ficam como estão, mais
  conservadores), `CreateGraphicsPipeline(pools, ...)`, `GetGraphicsEnvironments`, `Common::LogBudget`, o modelo de
  política `flush_clean_on_e` (entrada, projeção, linha, caso de política, filho do back-stats), o `policy-harness` e o seu
  `mutants.py`.
- **Previsto X (10.65.2, hipótese):** 0 a −3 ms por quadro no Ocarina e no FE, condicionado às médias do estágio 4 por draw
  `lean` na linha `Occlusion lean` (`pixel UBOs`, `textures`, `storage`, `index programs`): perto de 0, o ganho fica na GPU
  e não move `GPUBack`/`GPURender`. **Derruba:** imagem errada (sombras, oclusão, profundidade), `differ > 0` que não se
  explique pelo risco acima, `failed > 0`, crash ou validação Vulkan, ou ganho < 1,0 ms no Ocarina e no FE no A/B `off`
  contra `on`.
- **Não rodou:** build integrado, jogo e A/B (a nuvem não roda); `fingerprint.sh` (nada em `shader_recompiler/`);
  `frame-stats-harness` e os demais (o código tocado não entra neles); mutante da fiação em `vk_pipeline_cache.cpp` e
  `vk_rasterizer.cpp` (nenhum harness a cobre; a cobrem o `verify` e o A/B).

### 10.69 Leitura de `10.67` (D1-B1) e de `10.68` (`OCCL_LEAN`) (planejador, 2026-11-28; sobre `581b76d`)

- **`OCCL_LEAN` (10.68): aprovado na pré-revisão.** As três conferências de 10.66 fecharam com `arquivo:linha`; os
  desvios ficam (`alpha_to_one` recusado, texel buffers e corpo dividido só nos estágios 0..3, contadores que só crescem).
  Risco declarado aceito: `UsesDescriptorBuffer` pode dar `differ > 0` sem divergência de vértice; a rodada lê o log
  `[OcclLean]` antes de derrubar. Conferido no branch: `stats_sites`, docs e índice limpos. O relato saiu como 10.67 e
  foi renumerado para 10.68 (o parecer do revisor chegou com o mesmo rótulo).
- **D1-B1 (10.67): mantido.** Não se rebaixa (`roles/planner.md` 4): sobreposição observada em jogo, inclusive no braço
  de controle com a política padrão (quatro cópias adiantadas sinalizadas), e na sonda a leitura seguinte recebeu os
  bytes antigos. Os contadores de 10.50 viram o caso, mas não o impedem. **Pedido ao Neon:** um desenho que ponha a
  publicação dos bytes de uma cópia adiantada atrás de um limite de sincronização que já existe, ou restrinja essa
  publicação ao caminho em que o limite vale, com o custo medido contra o `trap-early` de hoje (a base nova deve a ele
  boa parte dos −7,5 ms do Ocarina, 32.194); e um caso com valores distintos de CPU e GPU para cópia adiantada e leitura
  sob demanda, como o revisor pede.

### 10.70 Relato: delta único do `EXP35` (`10.65.1`), peças 1 a 4 (codador, 2026-11-28; `605c6da..aa8e632`)

```text
Item: EXP35 delta (10.65.1, decisões 10.66), experimento atrás de `held_write_answer=collect-clean|collect-all`, padrão `mirror` sem mudar. Commits: `605c6da..aa8e632` (4 commits, um por peça: `3db0dde` peça 1, `6d26a58` peça 2, `b682bdc` peça 3, `aa8e632` peça 4); o relato e os docs no commit seguinte. Branch `coder/exp35-delta`, sem push. Relato: `critical-path-study.md` 10.70.
Harnesses: list-diag-harness: completo, 143 casos (5 novos `[exp35-memo]`; 3 `[!shouldfail]` de antes), -O2, TSan, ASan+UBSan, dois grãos, -O2 em ordem aleatória; gpu-written-lists-harness: 100 casos puros / 63 096 973 asserções e 24 de ganchos (2 novos puros, 1 novo de ganchos: o litmus de LW-B1 com duas threads), -O2 e ASan+UBSan, três ordens; policy-harness: 146 casos / 3212 asserções (3 novos), seis execuções e as seleções; back-stats-harness: 48 casos / 1286 asserções (o caso `policy-lines` com os 4 contadores novos no filho), -O2 e ASan+UBSan; stats_sites.py --check: 122/0.
Mutações: policy-harness 13 de 13 (11 novas `hwa-*` do memo e da página limpa, mais `hwa-covered-still-asks-the-lock` reescrita e o controle `hwa-collect-not-rechecked`; baseline 0 de 148); gpu-written-lists `mutants.py` 10 de 10 (7 `pages`, 3 `registry`; os `any-synchronized-*` antigos viraram `any-acquire-*`); `hooks_mutants.py` 5 de 5 (`held-recheck-no-fence` novo, morto pelo litmus em todas as rodadas: 195 a 447 de 400 000 rodadas sem as duas visões); back-stats 5 de 5 `collect-*`; list-diag 21 de 21 manuais (12 do `CollectPage`/`MemoEpoch`, 9 do `CleanPageMemo`), controle passa. Controles dos executores 11 de 11.
msvc-check: `sh tools/msvc-check/run.sh 605c6da`: 15 arquivos, 15 verificados, 0 parciais, 0 não verificados, 0 achados.
Não compilou na nuvem: `memory.cpp`, `vk_rasterizer.cpp`, `buffer_cache_base.h` (o `HeldWriteCollects`) e `back_thread_stats.cpp` (só pelo back-stats-harness); só o `msvc-check`.
Só o Windows confirma: o A/B (`windows-pending.md`); imagem certa com `collect-*`; a linha `Held write collect` com `clean page memo hits` alto e `clean pages GPU-modified when applied` em 0; `slow writes/s`; o `mirror` com as peças 1 e 2 contra o de 10.61.
Custo esperado: com `mirror` e `lock`, peça 1 tira um walk da `page_table` por escrita em página do rasterizador (`Write`, `WriteExclusive`, `WriteExclusive128`); peça 2 troca, por resposta segurada, o `LOCK OR` na linha compartilhada de `listed` por um fence (no MSVC x64, uma operação travada na pilha da thread) e um `load`; por `ListPages` (página nova de lista, raro) um fence e um `fetch_add` a mais. Fica rodando sempre: um `load` de `has_clean_pages` por `Gather`, um a mais em `HasCollected`, o laço vazio das páginas limpas em `ForEachHeld`, um bool lido por pedaço em `HandleRasterizerWrite`, a marca de bit novo em `GpuWrittenRegistry::NoteWrite`. Com `collect-*`: por escrita numa página, dois `load` acquire e o memo (4 entradas); no acerto, nada mais que o registro do recheck; na falta, a pergunta de antes e, se a página for limpa, `CollectPage` (a trava do gerenciador) no lugar de até 32 transformações de 4 B. Previsto (10.65.1, hipótese): FE com `collect-*` ≥ 1,0 ms abaixo do `mirror` só se cortar a espera de `CPUCore_3`/`0` acima do custo dos traps que ficam. Não medido.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Peça 2, o argumento (desvio: um fence a mais na frente).** Ordem total `S` do C++20 (`[atomics.order]` 4). Convidado: grava, `Fg` (fence `seq_cst`, um por `CompleteHeldAnswers`, antes do laço), `L` (load `acquire` da palavra de `listed`). Frente: `M` (`fetch_or` `seq_cst` em `ListPages`), `Ff` (fence `seq_cst`), lê a página para o snapshot. Se `L` lê valor anterior a `M`, então `Fg` precede `M` em `S` (4.3) e portanto `Ff`; se o snapshot não visse a gravação, `Ff` precederia `Fg` (4.4): contradição, o snapshot vê a gravação. Se `L` lê o bit de `M`, a geração anda depois da gravação, como antes. O desenho pedia só o `seq_cst` em `M`: no C++ o `M` sem fence depois dele não ordena a leitura do snapshot (só fences e operações `seq_cst` entram em 4.4), por isso `Ff`; no x86 o `LOCK OR` já é barreira completa, então `Ff` não aparece em nenhum teste daqui (não é mutante). `ListPages` roda uma vez por página nova de lista.
- **Desvio: `ListPages` também move a época do memo** (`SessionCleanMemoGpuEpoch`). Sem isso, uma página que vira de lista continuaria no memo até o próximo `Gather` e as escritas nela pulariam a trava (página de lista vai à trava em todo modo, 10.59); o recheck depois da gravação seguiria certo, mas o `OnCPUWrite` (a retirada das palavras) não rodaria.
- **Lacuna (10.66, registro no acerto):** `NoteCollectedBy` descarta a faixa igual à última que a thread registrou **e ainda não completou**. Não guarda a página entre gravações: toda gravação completa (`CompleteHeldAnswers`) e o recheck depois dela é o que fecha o LW-B1; guardar entre gravações deixaria sem recheck uma página que virou de lista entre duas escritas. Na prática o descarte só age entre aliases de uma mesma escrita; o custo por acerto é um registro de 16 bytes numa thread-local, não um empurrão em vetor.
- **Lacuna: página limpa em `collect-all` só com `gpu_written_lists` ligado** (`CollectedIsClean`): sem o consumidor nada marca `SessionGpuWrittenPages` e toda página pareceria limpa; aí `collect-all` segue no `Collect` exato.
- **Lacuna: o memo e o `CollectPage` não rodam com as notícias do `EDEN_LIST_DIAG`** (`ListDiag::NoticesEnabled()` por escrita); o `GatherT<Diag = true>` entrega as páginas limpas igual, se houver.
- **Lacuna: identificar a página inteira na aplicação.** `OnCachedWritesCollected` reconhece a página do `CollectPage` por `IsWholeCleanPage` (4 KiB alinhados; as transformações têm no máximo 2 KiB) e, se ela estiver GPU-modificada ao aplicar, conta `clean pages GPU-modified when applied` (todo nível) e avisa `[HeldWriteAnswer] a clean page held whole ...` (16 vezes). A página inteira sobe da memória do convidado por cima de bytes da GPU que a CPU não escreveu: **risco declarado, esperado 0.**
- **Lacuna: o memo guarda o `HeldWriteMirror*` por núcleo** (`HeldWriteMirror::PendingMirror()` depois da pergunta que respondeu `CoveredClean`); o espelho vive com o buffer cache da sessão, mais que as escritas dos núcleos; `Memory::SetGPUDirtyManagers` esvazia os memos.
- **Os bits `in_flight` do `MemoEpoch`** não mudam o resultado: a soma depois da troca muda sempre o valor, e o memo compara por igualdade. Ficaram como o desenho pede; os mutantes deles morrem pelos casos diretos do `CleanPageMemo`, não pela corrida.
- **Largura (dito no desenho, conferir na imagem):** com `collect-*` a página limpa é aplicada inteira: `texture_cache.WriteMemory`, `pipeline_cache.InvalidateRegion` e o `WriteMemory` do buffer veem 4 KiB em vez dos bytes; uma textura ou programa na mesma página é invalidado a mais. No D1, `ForEachHeld` vê a página inteira (o pouso pula mais, a entrada adiantada cai mais).
- **Reaproveitado:** `PendingHeldAnswers`/`CompleteHeldAnswers`, `HeldWriteCollects`, `OnCachedWritesCollected`, a linha `Held write collect` e o caso `policy-lines`, os `Gates`/`TestHooks` do list-diag (um ponto novo `g.clean_decided` no `GatherT`), `tools/common/header_mutants.py` e os executores de mutantes dos harnesses.
- **Não rodou:** build integrado e jogo (a nuvem não roda); mutante do fence da frente (`ListPages`), igual no x86; os mutantes inteiros dos scripts (só os da área, AGENTS.md 6); os mutantes do list-diag são manuais (o harness não tem script), com o executor no scratchpad.

### 10.71 Leitura do delta do EXP35 (`10.70`) (planejador, 2026-11-28; sobre `4b44ef9`)

- **Aprovado na pré-revisão.** O argumento de equivalência da peça 2 confere; o fence a mais em `ListPages` é necessário
  (sem ele o `fetch_or` sozinho não ordena a leitura do snapshot) e o litmus de duas threads derruba o mutante sem fence
  em toda execução. Conferido no `dev`: `stats_sites`, docs e índice limpos.
- **Risco declarado aceito para o experimento:** a página limpa aplicada inteira sobe a memória do convidado por cima de
  bytes que a GPU tenha escrito na página depois da coleta (`clean pages GPU-modified when applied`, aviso
  `[HeldWriteAnswer] a clean page held whole`). Só com `collect-*`; promover exige esse contador em 0 no A/B.
- **As peças 1 e 2 mudam o caminho padrão** (exatas, sempre ligadas, em `memory.cpp` e no recheck do LW-B1): vão ao
  revisor agora, sem esperar o A/B do `collect-*`.

### 10.72 Relato: `occl_lean`, `flush_clean_on_e` e o delta do `EXP35` numa build (testador, 2026-11-28; build `4c64b88d`)

```text
Item: rodada do handoff do testador (10.63, 10.68, 10.70): `occl_lean`, `flush_clean_on_e` e o delta do EXP35; build `4c64b88d` (dev), `Release`, `medio`, mesma sessão (07:15–08:04). Ocarina embaixo da sacada, FE na praça; 26 partidas. Ordem por jogo: `occl_lean=verify`, depois base, occl, flush, cc, ca | ca, cc, flush, occl, base (alternadas), depois `flush_clean_on_e=on` e base, os dois com `native_read_back=trap-early-check`. O braço base (`medio`, os três no padrão: `occl_lean=off`, `flush_clean_on_e=off`, `held_write_answer=mirror`) é comum aos três A/B. Janela: `quit` − 36 a − 6, `perf_report --from/--to`; médias das linhas de relatório na mesma janela.
Logs: zip `2b7a5be` no branch `logs`.
Parei por: fim da rodada.
```

| Jogo, braço | Quadro médio (ms), partida 1 / 2 | `1% low` (FPS) | `>40 ms` (/min) | `back` / `render` (`Threads:`, %) | Imagem |
| --- | --- | --- | --- | --- | --- |
| Ocarina base | 34,4 / 34,5 | 17,0 / 22,7 | 114 / 120 | 76 / 37 | certa |
| Ocarina `occl_lean=on` | 34,3 / 35,0 | 23,0 / 21,4 | 98 / 212 | 76 / 36 | certa |
| Ocarina `flush_clean_on_e=on` | 34,2 / 34,9 | 22,9 / 22,2 | 118 / 168 | 77 / 35 | certa |
| Ocarina `collect-clean` | 33,4 / 33,8 | 23,3 / 23,4 | 62 / 52 | 76 / 37 | certa |
| Ocarina `collect-all` | 34,0 / 33,5 | 22,4 / 22,0 | 88 / 88 | 75 / 36 | certa |
| Ocarina base + `trap-early-check` | 53,5 | 10,6 | 1125 | 55 / 25 | certa |
| Ocarina `flush_clean_on_e=on` + `trap-early-check` | 53,1 | 16,7 | 1134 | 55 / 23 | certa |
| FE base | 39,8 / 39,6 | 17,9 / 18,1 | 656 / 642 | 70 / 28 | certa |
| FE `occl_lean=on` | 39,1 / 39,1 | 18,2 / 18,2 | 566 / 578 | 71 / 28 | certa |
| FE `flush_clean_on_e=on` | 39,9 / 39,8 | 17,0 / 17,7 | 678 / 680 | 69 / 29 | certa |
| FE `collect-clean` | 39,9 / 40,2 | 21,0 / 20,8 | 633 / 712 | 66 / 28 | certa |
| FE `collect-all` | 39,9 / 39,9 | 21,0 / 21,6 | 600 / 618 | 66 / 29 | certa |
| FE base + `trap-early-check` | 39,5 | 17,8 | 594 | 69 / 28 | certa |
| FE `flush_clean_on_e=on` + `trap-early-check` | 39,4 | 17,9 | 556 | 69 / 29 | certa |

- **Ruído:** entre as duas partidas do mesmo braço, até 0,7 ms no Ocarina (`occl` e `flush`) e até 0,3 ms no FE. O patamar do FE base (39,7 ms) não se compara com o `mirror` de 10.61 (37,9 ms): outro dia, outra build (o `mirror` daqui já tem as peças 1 e 2 de 10.70).
- **`occl_lean=verify`** (uma partida por jogo): `differ 0` e `failed 0` em todas as janelas; `vertex side compared 0`; nenhuma linha `[OcclLean] the pixel-less pipeline ...`. Imagem certa.
- **`occl_lean=on`:** Ocarina 34,65 ms contra 34,45 (base), sem diferença fora do ruído; FE 39,1 contra 39,7 (−0,6 ms nas duas partidas). Linha `Occlusion lean`: Ocarina ~28,5 mil draws `lean`/s de ~79 mil, FE ~38 mil de ~96 mil; `drawn lean` igual ao `lean`, `not ready` ~0, `failed 0`. As médias do estágio 4 por draw `lean` dão **0,00** em `pixel UBOs`, `textures`, `storage` e `index programs` nos dois jogos, e `siblings made 0, found 0`. `GPUBack`/`GPURender` não existem no log desta build: a tabela traz `back`/`render` de `Threads:`.
- **`flush_clean_on_e=on`:** quadro igual ao base nos dois jogos. `memory flush` em `E waited for R`, na janela: Ocarina 5,3 / 6,2 ms/s contra 6,0 / 5,4 no base (não os 28,2 ms/s de 10.63: na janela da cena, o log inteiro dá ~20); FE 0,0 nos dois. Linha `Flush clean on E`, Ocarina: testados ~3440/s, pulados ~1960/s; presos por buffer ~1190/s, query ~1/s, **textura com R atrasado ~290/s**, textura com página de imagem 0/s; fora de E ~1160/s. FE: testados ~930/s, todos pulados, nenhum preso; fora de E 300 a 675/s. Com `trap-early-check`: `differing 0 reads, 0 bytes` nos 4 logs; `raced after check` 4 no Ocarina com `flush` (0 sem); o Ocarina com `trap` roda a ~53 ms nos dois braços (fora do teto de 50 ms do `wait_stable`; a partida com `flush` foi fechada à mão pelo roteiro do `LEIA-ME`, a de base usou uma cópia da rota com teto de 70 ms).
- **Delta do EXP35:** Ocarina `collect-clean` 33,6 ms e `collect-all` 33,75 contra 34,45 (−0,7 a −0,85 ms, `>40 ms/min` de ~117 para 57 e 88); FE 40,05 e 39,9 contra 39,7 (sem ganho de quadro; `1% low` de ~18 para ~21 FPS nos quatro). Já não há a perda de ~6 ms de 10.61. `OnCPUWrite` (espera): Ocarina 116 → 18 (`clean`) e 6 ms/s (`all`); FE 845 → 5 e 0 ms/s. **`slow writes/s`** continuam altas: Ocarina 0,8 M → 1,8 M; FE 1,1 M → 11,6 M. Linha `Held write collect`, por segundo: Ocarina coletadas ~6 mil (`clean`) e ~17 mil (`all`), `clean page memo hits` ~1,05 M, `misses` ~0,79 M, páginas limpas ~5,9 mil; FE coletadas ~29 mil e ~39 mil, `hits` ~10,7 M, `misses` ~1,14 M, páginas limpas ~29 mil; `semaphore acquires` 0.
- **`clean pages GPU-modified when applied` não deu 0:** em todas as janelas dos braços `collect-*` dos dois jogos, ~380 por janela no Ocarina e ~3 280 no FE, nos dois modos. Cada log `collect-*` tem 25 a 29 linhas `[HeldWriteAnswer] a clean page held whole at 0x... is GPU-modified when its write is applied; the whole page is uploaded from guest memory` (o resto parece não ir ao log; os endereços se repetem, por exemplo `0x14f24f000` a `0x14f26d000` no Ocarina). A imagem saiu certa nesses braços, a olho, no print da rota.
- **Conferências:** `[OcclLean] occl_lean=...`, `[FlushCleanOnE] flush_clean_on_e=on` e `[HeldWriteAnswer] held_write_answer=collect-*` uma vez em cada log do braço; `[SessionLifecycle]` `violations=0` nos 26 logs; nenhuma queda nem travamento; camada de validação não ligada.
- **Não rodou:** Bananza e Pokopia; perfil de CPU e ETL (com o usuário); uma só partida de cada braço com `trap-early-check`.

### 10.73 Leitura de `10.72` e próximo passo: limpeza e porte em lote das pontas novas (planejador, 2026-11-28; sobre `b259fab`)

Régua (usuário, 2026-11-28, `AGENTS.md` 4.1): fica o que ganhar ≥ 1 ms acima do ruído, com imagem certa e sem custo lateral.

- **`occl_lean`: sai.** Ocarina sem diferença (ruído 0,7 ms); FE −0,6 ms (ruído 0,3). As médias do estágio 4 por draw
  `lean` dão 0,00 nos dois jogos: o pixel desses draws não liga recurso, e não há trabalho de CPU a cortar. O
  `verify` deu `differ 0`, `failed 0`. Ressalva: `siblings made 0, found 0` com `drawn lean` igual a `lean` não fecha
  (contador ou caminho); não se investiga, porque o item sai.
- **`flush_clean_on_e`: sai.** Quadro igual nos dois jogos; na janela da cena o `memory flush` é ~6 ms/s, não os 28,2 de
  `10.52` (o log inteiro dá ~20); 290/s presos por textura com R atrasado; `raced after check` 4 no Ocarina com ele.
- **Delta do EXP35 (`collect-*`): sai** (corte de `10.62`). Ocarina −0,7 a −0,85 ms (dentro do ruído de 0,7), FE sem
  ganho; `clean pages GPU-modified when applied` ~380 (Ocarina) e ~3.280 (FE) por janela, o risco declarado em `10.71`
  acontecendo. Ficam as peças 1 e 2 (exatas, caminho padrão), com o revisor.
- **Limpeza (mecânica, um commit por item):** reverter o código, testes, mutantes e as linhas de `env-switches.md`,
  `code-index.md` e `stats_sites` de `occl_lean` (`db48233`, `456affc`, `317819d`, `d5adbed`), `flush_clean_on_e`
  (`6d366fa`, `945ec82`, `5aa07d8`) e `collect-*` (`e227981`, `11d2ae8`, `dadb498`, `45eabf9`, `3c6e1fb`, `d6c084f`,
  `b682bdc`, `aa8e632`), mantendo `3db0dde` e `6d26a58` (peças 1 e 2) funcionando; os relatos ficam.
- **Próximo:** porte em lote das mudanças pequenas já provadas nas pontas novas (`xLichx` `nx2` `d17f0eee`, `xFritchx`
  `main` `15345d1` / v6.5), sem `if` por jogo, como experimento barato (`AGENTS.md` 4.1): um build, o lote medido junto,
  separado só se houver regressão ou erro de imagem. O levantamento começa pelo `xLichx`. O PGO fica fora da régua.

### 10.74 Relato: limpeza de `occl_lean`, `flush_clean_on_e` e `collect-*` (codador, 2026-11-28; `259e178..0d96d98`)

```text
Item: limpeza de 10.73. Commits: `259e178..0d96d98` (3 commits). Relato: `critical-path-study.md` 10.74.
Harnesses: policy-harness 123 casos / 1876 asserções (6 execuções, -O2 e ASan+UBSan, declarada e sementes 11 e 12) mais 11 processos isolados; back-stats-harness 48 casos / 1278 asserções, 6 execuções; list-diag-harness 137 casos nos 3 builds e 2 grãos (3 `[!shouldfail]` esperados); gpu-written-lists-harness 98 casos puros e 23 de ganchos, 6 execuções cada; stats_sites 122 sites / 0 problemas.
Mutações: policy `held-answer-default-lock`, `-projection-inverted`, `-mirror-note-missing` 3 de 3; hooks `held-answer-not-kept`, `held-recheck-never-bumps`, `-always-bumps`, `-reads-held-bits`, `-no-fence`, `any-acquire-inverted` 6 de 6; pages `any-acquire-skips-last-page`, `-ignores-mask`, `-wrap-false`, `-past-space-false`, `any-synchronized-not-any-acquire`, `mark-ordered-sets-no-bit` 6 de 6 e `bits-not-marked` 1 de 1; back-stats `answers-total-is-window`, `locks-line-basic` 2 de 2; controles 0.
msvc-check: 0 findings (25 arquivos, 0 não verificados).
Não compilou na nuvem: `memory.cpp`, `vk_rasterizer.cpp`, `vk_graphics_pipeline.*`, `vk_pipeline_cache.*`, `query_cache*.h` (só o `msvc-check`).
Só o Windows confirma: que o build do `dev` compila e que Ocarina e FE seguem iguais ao braço padrão (as peças 1 e 2 seguem no caminho padrão).
Custo esperado: nenhum caminho novo; saem testes de política por draw (`TryPostDraw`), `FlushRegion` e a pergunta de página limpa de `HandleRasterizerWrite`.
Lacunas locais decididas: o litmus de LW-B1 de `cache_hooks.cpp` usa `AnswerHeld` em vez de `NoteCollected`; os mutantes `any-acquire-*` de `gpu-written-lists-harness/mutants.py` foram mantidos.
Parei por: fim da entrega.
```

- Peças 1 e 2 intactas (verificado): `memory.cpp` `HandleRasterizerWrite(..., host_ptr)`, `held_write_mirror.h` `CompleteHeldAnswers`/`ListPages`, `gpu_written_pages.h` `AnyAcquire`/`AnySynchronized`. O revert de `aa8e632` tinha levado de volta os mutantes `any-synchronized-*` antigos; refeitos.
- `NoteOcclLeanCandidate` e o contador `occl_lean_candidates` ficam como antes de `db48233` (0 referências aos demais símbolos de `occl_lean`, `flush_clean_on_e`, `CollectMode`, `CleanPageMemo`, `CollectPage`, `MemoEpoch`, `SessionCleanMemoGpuEpoch`, `Held write collect`).
- A linha final de `validation-log.md` em `origin/dev` termina em `>>>>>>> origin/dev` solta, fora desta entrega.

### 10.75 O piscar do Ocarina é o `macro_query_reads=stale`; pedido de desenho ao Neon (planejador, 2026-11-28; sobre `c619779c`)

- **Bissecção do usuário (medido, a olho, no Ocarina girando a câmera):** pisca de `6a2fd10` a `d9e30446`; não pisca em
  `2f58f26` nem com `render_thread=on` ali; `render_thread=off` resolve hoje. Entrou com `233d9af0` (as onze políticas da
  base nova). Na build `d9e30446`, só `macro_query_reads=exact` corrige a imagem, com ~5 FPS a menos (27 contra ~32,
  overlay, uma partida).
- **Mecanismo (verificado no código; a ligação com a cena é hipótese forte):** `stale` deixa a leitura de memória da macro
  num report de contador seguir sem alcançar R (`render_view.h`, `DecideMacroQueryRead`; "reports R has not played yet
  may lag"). No Ocarina, a macro `0xe2c` faz renderização condicional lendo por DMA dois resultados de query de 64 bits
  (+0 e +16), compara e escreve `render_enable.mode` (`xFritchx` `src/video_core/macro_hle_oot.h:314`, `E2C`): com o
  report ainda não tocado, a condição vira de quadro a quadro. `exact` alcança R e espera a GPU a cada leitura: o custo.
- **O que a referência faz:** `EDEN_NX2_OCCLUSION_HLE` troca a leitura dos contadores pelos registradores de renderização
  condicional (`0x554`/`0x555` = endereço do report, `0x556` = `IfEqual`/`IfNotEqual`), decididos pelo caminho de queries
  e pela renderização condicional da GPU; sem espera e sem valor velho. Lá a HLE é da macro do título (`macro_hle_oot.h`).
- **Pedido ao Neon (contrato; imagem errada passa à frente, `AGENTS.md` 1):** desenho curto que mantenha o desempenho do
  `stale` e a imagem do `exact`, sem `if` por jogo: reconhecer pelo efeito (leitura DMA de macro de um par de reports de
  contador cujo resultado só decide `render_enable`) e entregar a decisão ao nosso caminho de renderização condicional
  (`AccelerateConditionalRendering`, `render_view.h` `ClassifyAcrKind`), ou outra forma que o Neon ache melhor. Enquanto
  isso, o padrão segue `stale` (o `exact` custa 5 FPS) e o defeito fica aberto no plano; quem quiser a imagem certa já
  usa `EDEN_POLICY=macro_query_reads=exact`.

### 10.76 Desenho fechado do piscar: a comparação da macro postada na Render (usuário e planejador, 2026-11-28; sobre `aa983da3`)

Desenho do usuário; o planejador conferiu as armadilhas no código. Experimento barato (`AGENTS.md` 4.1), atrás de
`EDEN_MACRO_COND_POST=1`, desligado por padrão; com ganho e imagem certa, promoção (política, testes, revisão, A/B).

- **Reforço do diagnóstico:** `0xe2c` (entrada `0x142`) foi a única macro com DMA numa partida antiga, e as divergências
  vieram das leituras com escrita de report ainda na fila (`history/performance-roadmap-record.md:104–113`).
- **Ideia:** enfileirar a comparação na Render, na posição da macro, e deixar a GPU decidir se desenha; some a leitura de
  volta para a CPU que custa os ~5 FPS do `exact`.
- **Armadilhas (verificadas):** (1) o caminho lento de `AccelerateConditionalRendering` chama `CatchUpRender(Query)` para
  `IfEqual`/`IfNotEqual` (`vk_rasterizer.cpp:4724`); (2) com `gpu_accuracy` abaixo de High, o comparador Vulkan encerra a
  renderização condicional e devolve `true` sem predicado (`vk_query_cache.cpp:1664–1667`): o draw passa sempre. (3) Na
  referência, o ramo `E2C` existe na v6.5 mas `OcclusionHle()` volta `false` nos contextos de produção: mostra a
  equivalência da comparação, não valida o desempenho.
- **Passos:** (1) reconhecer o efeito no bytecode, com `MacroEffects` como filtro: provar que o DMA só alimenta a
  comparação de 64 bits em `+0` e `+16` cujo único efeito é decidir `render_enable`; guardar o resultado por entrada e
  geração do código; se o modo puder ser lido pela CPU ou por outra macro, materializar o `True`/`False` original a partir
  do resultado congelado naquele ponto. (2) Postar um pacote de comparação, reaproveitando de `TryPostWaitForIdle` a
  reserva de queries e a preparação dos buffers (`vk_rasterizer.cpp:4423–4498`): a Render toca antes os reports
  anteriores, resolve o predicado com `ConditionalRenderingResolvePass` (`resolve_conditional_render.comp:23–28`) e o
  aplica aos draws seguintes; o pacote só é aceito quando o backend consegue instalar o predicado, senão essa chamada usa
  a leitura exata. (3) Medir as quebras de render pass (o passe roda fora dele, `vk_compute_pass.cpp:431–475`); se pesar,
  reusar o predicado enquanto as versões dos dois reports e o modo forem os mesmos; se ainda pesar, fundir a comparação
  com a redução de queries quando os dois valores já estiverem nela.
- **Medida:** Ocarina embaixo da sacada e no ponto do piscar, `medio`: padrão (`stale`, pisca), `macro_query_reads=exact`
  e `stale` + `EDEN_MACRO_COND_POST=1`. Passa se a imagem não piscar e o quadro ficar a ≤ 1 ms do `stale`. Contadores na
  linha `Render thread`: comparações postadas, recusadas por predicado não instalável (caíram no exato), quebras de render
  pass. A `gpu_accuracy` da partida vai ao relato.

### 10.77 Relato: 10.76 passos 1 e 2 atrás de `EDEN_MACRO_COND_POST=1` (codador, 2026-11-28; `6ae1088b..a83dc341`)

```text
Item: 10.76 passos 1 e 2 (experimento, AGENTS.md 4.1). Commits: `6ae1088b..a83dc341` (2 commits). Relato: `critical-path-study.md` 10.77.
Harnesses: back-stats-harness: 48 casos / 1278 asserções, 6 execuções; stats-sites: 122 sítios, 0 problemas.
Mutações: nenhuma (experimento, sem teste novo).
msvc-check: 8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `maxwell_3d.cpp`, `vk_rasterizer.cpp`, `vk_query_cache.cpp`, `back_thread_stats.cpp` (só a sintaxe do msvc-check).
Só o Windows confirma: o reconhecimento da `0x142` no log, a imagem sem piscar e o quadro contra `stale` (`windows-pending.md`).
Custo esperado: com a chave, um WFI postado e um dispatch por chamada reconhecida e 3 execuções do interpretador na frente; sem ela, um teste de flag por macro da frente e por escrita IfEqual/IfNotEqual.
Lacunas locais decididas: fila frente→trás casada por endereço e modo; leitores de 0x556 recusam; predicado por entrada própria; ver abaixo.
Parei por: fim da entrega.
```

- **Desvio (onde roda):** no padrão a macro não roda em E: roda na frente do split ou vai inteira à trás (`maxwell_3d.cpp`
  `FrontRunMacro`, `FrontRunOnBack`, `macro_on_back` On). O reconhecimento entra na frente, antes do `FrontRunOnBack`; a frente
  manda `render_enable` = endereço lido, `IfEqual`/`IfNotEqual`, e devolve o endereço anterior; a trás casa a escrita com a
  fila (`macro_cond_post.h` `PostQueue`) em `AccelerateConditionalRendering` e posta. Com `EDEN_GPU_SPLIT` ≠ 2 não age.
- **Predicado (lacuna decidida):** não passa por `HostConditionalRenderingCompareValues` (o atalho abaixo de High); entrada
  própria `HostConditionalRenderingCompareResolved` instala em qualquer `gpu_accuracy`. Recusa (cai no exato: R alcançado,
  sem predicado, leitura do `ProcessQueryCondition`): driver Qualcomm/ARM/Turnip, sem a extensão, 24 bytes não contíguos,
  ou recusa do WFI postado (contexto, fence `Accurate`, amostras só na CPU, TFB, outro streamer, páginas incertas, orçamento).
- **Leitura do modo (lacuna decidida):** recusa em vez de materializar: se alguma macro da tabela de posições pode ler
  `0x556` (ou lê endereço calculado), toda chamada recusa, com log. Resíduo declarado: `Replay` da sombra de `0x556`
  depois de uma postagem refaz a comparação no endereço corrente; `Replay` na própria chamada recusa.
- **Grau do reconhecimento:** sondagem, não prova (3 DMAs sintéticos por chamada, 7 na primeira de cada início e geração).
  Conferido só numa macro equivalente à `E2C` montada à mão (scratch, sem harness): reconhecida com `p0` 0 e 1; a que só
  compara a palavra baixa é recusada; uma escrita a mais cai no filtro. O bytecode real do Ocarina não está no repositório.
- **Quebras:** cada postagem é um WFI (barreira fora do render pass) mais o dispatch; o contador conta o pacote que achou
  render pass aberto. O passo 3 (reuso, fusão) não entrou.

### 10.78 Leitura de `10.77` (`EDEN_MACRO_COND_POST`) (planejador, 2026-11-28; sobre `358ba8a4`)

- **Aprovado para medir.** O desvio fica: no padrão a macro roda na frente do split (e vai inteira à trás por
  `FrontRunOnBack`), não em E; o reconhecimento entra na frente e a trás casa a escrita de `render_enable` por uma fila.
  A instalação do predicado não passa pelo atalho de baixa precisão (`HostConditionalRenderingCompareResolved`), então vale
  em `gpu_accuracy` Normal.
- **Custos a ler na rodada:** o reconhecimento roda o interpretador três vezes por chamada (sete na primeira de cada
  geração), na frente; cada comparação postada custa um WFI postado e um dispatch. A rodada lê `front` e `render` em
  `Threads:` e os contadores `macro_cond_post` (postadas, recusas por predicado e por reconhecimento, quebras de render
  pass, `target misses` = 0).
- **Não verificado:** a macro real do Ocarina (o bytecode não está no repositório); se o reconhecimento recusar, o contador
  diz, e a imagem segue piscando.
- O planejador pôs a linha do `macro_cond_post.h` no `code-index.md` (o `code_index --check` pede para arquivo novo).


### 10.79 Relato: delta de 10.78 em `EDEN_MACRO_COND_POST` (codador, 2026-11-28; `50609f2d..ac5ac1b1`)

```text
Item: 10.76, delta de 10.78 (experimento). Commits: `50609f2d..ac5ac1b1` (1 commit). Relato: `critical-path-study.md` 10.79.
Harnesses: back-stats-harness: 48 casos / 1278 asserções, 6 execuções; stats-sites: 122 sítios, 0 problemas.
Mutações: nenhuma (experimento, sem teste novo).
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `maxwell_3d.cpp` (só a sintaxe do msvc-check).
Só o Windows confirma: postagens da `0x142` acima de 0, leituras materializadas da `0x32`, imagem e quadro.
Custo esperado: não candidata, uma busca num mapa; candidata, uma execução isolada do interpretador por chamada no lugar da sua; leitura de registrador da frente, uma comparação de índice a mais.
Lacunas locais decididas: a leitura materializada guarda o valor até a próxima escrita do registrador; os itens 1 e 2 num commit só (o cabeçalho é comum).
Parei por: fim da entrega.
```

- **Leitura do modo:** a frente lê registradores de macro só em `maxwell_3d.cpp` `FrontRunMacro`, no lambda `read` (o JIT
  recebe o mesmo); macro que lê registrador não vai à trás (`macro_effects.h` `Eligibility::RegisterRead`). O teste do índice
  `0x556` com a postagem pendente fica nele, para toda macro: uma comparação a mais. Pendente e o registrador ainda com o
  `IfEqual`/`IfNotEqual` enviado: drena a trás e lê o report fora do `MacroQueryReadScope` (exato), contado e com aviso.
- **Sondagem:** por chamada roda uma execução isolada com palavras iguais, que dá o endereço e o valor (os dois vêm dos
  parâmetros, então não dá para guardar por início); ela substitui a execução da própria macro. A prova de sete sondas
  roda uma vez por início, geração e valor (`IfEqual` ou `IfNotEqual`); falha guardada também.
- **O que eram as ~520 mil recusas/s (hipótese):** contavam também as chamadas de macros fora do filtro (métodos não
  conhecidos ou DMA com mais efeitos), a cada chamada; agora só candidatas recusadas contam. Quantas macros a frente chama por
  segundo sai na linha das escritas de macro da frente (`DrawPathStats::FormatMacroWrites`, invocações), só no nível `full`.

### 10.80 Relato: o piscar do Ocarina com `EDEN_MACRO_COND_POST` (testador, 2026-11-28; build `2e02a628`)

```text
Item: handoff do testador (10.75 a 10.79), três braços `medio` no Ocarina; build `2e02a628` (título da janela conferido), uma instância só. Rodou `medio` e `medio; EDEN_MACRO_COND_POST=1`; parei aí (queda e piscar com `posted` > 0). `macro_query_reads=exact` não rodou.
Rota: `tools/debug-server/routes/oot-flicker-sweep.json` (carga, 40 s parado embaixo da sacada, depois 7 passos de 20 quadros de `right_stick` à direita, print a cada passo). `oot-sign.json`: a mesma carga e 32 quadros à direita, termina no ângulo que estoura (usuário: ~90 a 129 graus).
Logs: zip `5759472` no branch `logs` (os 54 logs do dia; os desta rodada são `20261128-175828` e `20261128-180216`).
Parei por: condição de parada do handoff.
```

| Braço | Quadro parado embaixo da sacada (janela de 30 s) | `1% low` | `>40 ms/min` | `Threads:` front / back / render (%) | Pisca |
| --- | --- | --- | --- | --- | --- |
| `medio` | 33,5 ms (mediana 32,7), log 59–89 s | 23,0 | 48 | 45 / 78 / 35 | sim: estoura no passo 2 (40 quadros à direita); brilho parcial no passo 7; os outros passos normais |
| `medio; EDEN_MACRO_COND_POST=1` | 60,8 ms (mediana 60,5), log 80–110 s | 14,1 | 987 | 28 / 45 / 35 | sim, já no ângulo da carga, sem girar: a tela toda estoura |

- **`gpu_accuracy`:** a do perfil `medio`, sem mudança.
- **Com a chave:** a cena ficou em ~61 ms, fora do teto de 50 ms do `wait_stable`; a rota parou ali e o quadro foi medido numa janela de 30 s depois da carga, sem girar a câmera. Trecho `macro_cond_post` da linha `Render thread`: `posted` ~11 100/s, `refused (no predicate, exact read)` ~6 600/s, `refused (recognition)` ~245/s, `render pass breaks` ~10 400/s, `mode reads materialized` 0/s, `target misses` 0. Linhas `[MacroCondPost]` do começo: a macro `0x142` (geração 3828) `candidate` e `IfNotEqual: recognized`; `0x21`, `0x187`, `0x8`, `0x308` e `0x311` recusadas (`reads memory: not a candidate, methods not known`).
- **Hipótese (não medida):** a queda acompanha as ~10 mil quebras de render pass por segundo; o estouro com `posted` > 0 aponta para a comparação na GPU (10.79).
- **Não rodou:** `macro_query_reads=exact`; o `Avg` do overlay (o print do servidor não pega o overlay); a varredura da câmera no braço com a chave.

### 10.81 Leitura de `10.80` e o próximo experimento: a macro reconhecida desenha quando o report não pousou (planejador, 2026-11-28; sobre `27cc5189`)

- **`EDEN_MACRO_COND_POST=1` (comparação postada, a GPU decide): sai.** Medido pelo testador, uma partida por braço:
  `medio` 33,5 ms e pisca no passo 2; com a chave 60,8 ms e a tela toda estoura já no ângulo da carga. O
  reconhecimento funciona (`0x142` `IfNotEqual: recognized`; `posted` ~11 100/s; `mode reads materialized` 0), mas cada
  comparação quebra o render pass (~10 400/s) e leva um WFI, e o predicado resolvido decide "não desenha" errado: a mesma
  assinatura do Accurate sem vegetação (o usuário). Por quê a comparação na GPU erra (report lido antes de pousar ou
  condição invertida) fica hipótese; o caminho não volta sem essa causa achada.
- **Próximo experimento (barato, `AGENTS.md` 4.1), `EDEN_MACRO_COND_POST=2`:** reaproveita o reconhecimento da `0x142`
  (e a guarda em tempo de execução de quem lê o modo) sem pacote na Render: quando a leitura seria `stale` (o report
  ainda numa página que R não tocou, o mesmo teste de `DecideMacroQueryRead`), a chamada escreve `render_enable` como
  **sempre desenhar**; quando o report já pousou, segue o caminho de hoje (a macro lê o valor real). Num teste de
  oclusão, desenhar o que estaria oculto não muda a imagem (o teste de profundidade cobre): troca o piscar por algum
  trabalho a mais na GPU, sem espera, sem WFI e sem quebra de render pass. Hipótese a medir: imagem certa e quadro a
  ≤ 1 ms do `medio`. O braço `exact` entra na mesma rodada (custo limpo dele ainda não medido: os 27 FPS de antes
  tinham outra instância aberta).

### 10.82 Relato: `EDEN_MACRO_COND_POST=2`, a macro reconhecida desenha quando o report não pousou (codador, 2026-11-29; `95a27c73..25f6712a`)

```text
Item: 10.81. Commits: `95a27c73..25f6712a` (1 commit de código). Relato: `critical-path-study.md` 10.82.
Harnesses: back-stats-harness: 48 casos / 1278 asserções; stats-sites: 122 sítios, 0 problemas.
Mutações: nenhuma (experimento, AGENTS.md 4.1; sem teste novo).
msvc-check: 4 arquivos: 4 checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `maxwell_3d.cpp`, `vk_rasterizer.cpp/.h`.
Só o Windows confirma: o build, o piscar, o quadro, os contadores.
Custo esperado: só com a chave, uma vez por chamada reconhecida da `0x142` (teste de marcas, sem espera); Ocarina.
Lacunas locais decididas: o teste de "não pousou" só roda com `macro_query_reads=stale` (a política que alimenta as marcas); com `exact` toda chamada conta `ran`.
Parei por: fim da entrega.
```

- Teste de "não pousou": `RasterizerVulkan::MacroQueryReadIsStale` (o `DecideMacroQueryRead` do `FlushRegion`) sobre os 24
  bytes, dentro de `MacroQueryReadScope`, em E (a thread que roda os métodos do back), em `AccelerateMacroCondStale`.
- "Sempre desenhar" = `render_enable.mode` `True` (1; `AcrModeTrue`, `MacroCondPost::ModeTrue`), escrito no registro do
  back; o front segue com o modo da comparação e uma leitura de `0x556` por macro é exata (`FrontCondPostModeRead`, conta
  `mode reads materialized`). Pousou: R alcançado e `ProcessQueryCondition` lê as palavras exatas, como hoje.
- O `=1` não muda; com `=2` não há pacote nem WFI. Trecho da linha `Render thread`: `recognized`, `refused
  (recognition)`, `drawn (report not landed)`, `ran (report landed)`, `mode reads materialized`.

### 10.83 Relato do testador: o piscar do Ocarina com EDEN_MACRO_COND_POST=2 (build `34ac62f3`, 2026-11-28)
- **Estado:** medido; **parou** pela condição do handoff (queda no braço `=2`). Logs `cd434fc`.
- **Roteiro:** `oot-flicker-sweep.json`, perfil `medio`, uma instância, `Threads: 16`; janela de 30 s do marcador `status` +5 s (perf_report `--from/--to`), parado embaixo da sacada.
- **Ressalva:** a primeira rodada passou as chaves como variáveis de ambiente, que o `arm.py` não repassa; os três braços dela rodaram como `medio` puro (logs `212400`, `212550`, `212740`) e ficaram como medida de ruído. Os braços com chave rodaram de novo com a chave no perfil (logs `custom` `213007`, `213159`), e o log mostra a chave.

| Braço | Quadro médio | `1% low` | `>40 ms/min` | Pisca |
| --- | --- | --- | --- | --- |
| `medio` (3 partidas) | 33,6 / 33,2 / 32,7 ms | 22,3 / 23,0 / 24,1 | 70 / 68 / 32 | sim: passos 13 (1º giro) e 25 (último), chão branco |
| `medio EDEN_MACRO_COND_POST=2` | 45,6 ms | 18,7 | 1301 | não, nos 8 prints |
| `medio EDEN_POLICY=macro_query_reads=exact` | 38,1 ms | 22,1 | 276 | não, nos 8 prints |

- **`=2`:** `[MacroCondPost] on, mode 2` no log; macro `0x142` candidata e `IfNotEqual: recognized`; `0x21`, `0x187`, `0x8`, `0x308` e `0x311` recusadas (`methods not known`). Linha `Render thread` na janela: `recognized` ~25.000/s, `refused (recognition)` ~190/s, `drawn (report not landed)` ~24.400/s, `ran (report landed)` ~700/s, `mode reads materialized` 0/s.
- **Ruído entre as partidas `medio`:** 0,9 ms no quadro médio, 1,8 no `1% low`. Os dois braços com chave rodaram uma vez cada; as janelas têm menos de 1000 quadros (o `1% low` repousa em 7 a 10 quadros) e o perf_report avisa que o tempo por draw ainda assentava (−6 a −16%).
- **Não medido:** o `Avg` do overlay, porque o print do servidor não pega o overlay; o `Avg` acima é do CSV.
- **Refeito alinhado com a placa** (pedido do usuário: o brilho só ativa nesse ângulo): rota `oot-sign.json`, print no passo 14 e 40 s parado ali, janela `quit` −36 a −6 s, uma partida por braço (logs `7a455d9`).

| Braço (na placa) | Quadro médio | `1% low` | `>40 ms/min` | Pisca |
| --- | --- | --- | --- | --- |
| `medio` | 19,7 ms | 37,2 | 0 | sim: as plantas em volta do Link estouram de branco |
| `medio EDEN_MACRO_COND_POST=2` | 19,4 ms | 37,8 | 0 | não |
| `medio EDEN_POLICY=macro_query_reads=exact` | 20,2 ms | 39,2 | 0 | não |

- No `=2` na placa: `recognized` 11.441/s, `refused (recognition)` 52/s, `drawn (report not landed)` 9.824/s, `ran (report landed)` 1.621/s, `mode reads materialized` 0/s. Pelo critério do handoff, nesse ângulo o `=2` **passa** (não pisca, quadro a até 1 ms do `medio`). A queda a 45,6 ms da tabela de cima, na varredura embaixo da sacada, segue medida; uma partida por braço, ruído não medido nesta cena.

### 10.84 Decisão do usuário: `macro_query_reads=exact` volta a ser o padrão (planejador, 2026-11-29; sobre `bc856fc9`)

- **Decisão (usuário):** "não é uma pescadinha, é uma rave": a imagem certa vence (`AGENTS.md` 1). O padrão volta a
  `exact`; `stale` fica selecionável. Custo medido (`10.83`, testador, uma partida por braço): +4,9 ms embaixo da sacada
  (33,2 → 38,1 ms, ruído do `medio` 0,9 ms) e ~+0,5 ms na placa (19,7 → 20,2). O que derrubaria: um caminho que corrija a
  imagem mais barato que isso.
- **`EDEN_MACRO_COND_POST` sai inteiro** (`=1`: 61 ms e tela estourada, `10.80`; `=2`: corrige a imagem mas 45,6 ms
  embaixo da sacada, porque ~98% das chamadas caem em "report não pousou" e a oclusão do jogo fica desligada, `10.83`).
  Limpeza depois da troca do padrão.
- **Pedido ao Neon:** recuperar os ~5 ms do `exact` sem piscar. O que já se sabe: a macro `0x142` é a única leitura de
  report que decide imagem (`10.75`); ~25.000 chamadas/s embaixo da sacada, ~700/s com o report já pousado; "sempre
  desenhar" custa caro, a espera também. Uma direção: o último resultado já pousado de cada report (por endereço), em vez
  do valor que estiver na memória ou de esperar; outra: esperar só o pacote que escreve aquele report, não alcançar a
  Render inteira. O desenho diz o que derruba cada uma.

### 10.85 Parecer do diff do EXP35, peças 1 e 2, sobre `3db0dde` e `6d26a58` (revisor, 2026-11-29)

**Veredito:** peça 1 aprovada. Peça 2 bloqueada. [B] abertos: EXP35-B1.

- **Peça 1.** A escrita comum e as duas escritas exclusivas passam ao aviso o endereço já encontrado para a própria
  escrita. A ordem aviso, escrita e conclusão foi preservada, inclusive quando a tentativa exclusiva falha. As
  operações por bloco continuam resolvendo o endereço pelo caminho anterior.
- **[B] EXP35-B1. A peça 2 perde a sincronização dos bytes da lista no caminho padrão.** Uma escrita pode ser
  aceita sem trava enquanto a página ainda é tratada como buffer comum. Se essa escrita termina e a frente
  registra a página como lista logo depois, a verificação da CPU não marca a lista como alterada. Nessa ordem,
  o registro antigo adquiria a publicação da CPU. Com a troca, ele já não adquire a gravação. A ordenação
  entre as barreiras explica o teste com dados atômicos, mas falta a relação de sincronização para os bytes
  comuns que a frente copia ao aplicar a escrita ou preparar a lista. Isso quebra a garantia de LW-B1 no fluxo
  normal que registra páginas com uma escrita pendente. Uma cópia incorreta pode chegar à lista que o emulador executa.
  Na sonda com o registro real e bytes comuns, o ThreadSanitizer acusou a corrida só com a peça 2.
  Fecha quando a publicação e a cópia voltarem a ter uma relação de sincronização comprovada, ou o caminho
  anterior for restaurado. Para manter a otimização, o teste precisa representar os bytes reais e os dois
  resultados possíveis do registro, com e sem invalidação da lista.
- **[D] EXP35-D1. Custo das peças no padrão ainda sem medida isolada.** O A/B de 10.72 já tinha as duas peças no
  controle. A retirada da segunda busca faz menos trabalho por escrita. Já a barreira da peça 2 roda a cada
  registro, inclusive para páginas conhecidas, enquanto o custo que ela substitui foi estimado no modo coletor
  já retirado. Se a troca voltar, compare no modo padrão a cauda do quadro e a espera dos núcleos no FE, com a
  mesma rota e a mesma configuração. A queda do contador de trava no modo retirado não se traduziu em ganho de
  quadro, então não há motivo para reabrir aquela frente.

**Rodou:** sonda C++ com duas threads, comparando antes e depois da peça 2 com ThreadSanitizer. Usou o registro
real e modelou a memória do jogo. O sanitizador do GCC avisa que não instrumenta barreiras atômicas. A conclusão
sobre a perda da relação de sincronização vem da leitura do contrato e do caminho real, corroborada pela sonda.
**Não rodou:** Windows, jogo nem nova medição de custo. Harnesses da entrega em 10.70 e 10.74.

### 10.86 Decisão sobre `10.85`: a peça 2 do EXP35 volta ao caminho antigo (planejador, 2026-11-29; sobre `e01d2618`)

- **Peça 1 aprovada** (`3db0dde`): fica.
- **EXP35-B1 mantido, sem rebaixar** (`roles/planner.md` 4): corrida nos bytes de lista que o emulador executa, no
  caminho padrão (corrupção possível). **Decisão: restaurar o caminho anterior da peça 2** (`6d26a58`: `ListPages` com
  `acq_rel` e o recheck com `fetch_or`) em vez de provar a sincronização: a peça foi feita para o ping-pong de cache dos
  modos `collect-*`, que saíram (`10.73`); no `mirror` o ganho nunca foi medido, e a barreira nova roda em todo registro
  (`10.85`, EXP35-D1). O teste de duas threads (litmus do LW-B1) fica, com o `fetch_or`.
- O que derrubaria: uma medida no `mirror` que mostre custo do `fetch_or` acima de 1 ms no FE.

### 10.87 Relato: a peça 2 do EXP35 volta ao caminho antigo (codador, 2026-11-29; `3243d04e`, sobre `6697525a`)

Item: EXP35-B1 (10.85), decisão 10.86. Branch `coder/revert-exp35-piece2`, sem push. Peça 1 (`3db0dde`) intacta.

- **Feito.** Revert de `6d26a58`: `HeldWriteMirror::ListPages` volta a `acq_rel` sem o fence; o recheck
  (`CompleteHeldAnswers`) volta a `GpuWrittenPages::AnySynchronized` com `fetch_or(0, acq_rel)`; `AnyAcquire` e o fence do
  recheck apagados (busca em `src/` e `tools/`: 0 ocorrências). Conflito só em `cache_hooks.cpp` (a limpeza de 10.74 tirou o
  teste `collect-*` que o revert recolocaria: descartado); o litmus de duas threads (`[lw-b1-fence]`) fica contra o `fetch_or`.
  `mutants.py` volta aos `any-synchronized-*` (5); `hooks_mutants.py`: `held-recheck-reads-held-bits` e
  `any-synchronized-inverted` no caminho antigo, `held-recheck-no-fence` e `any-acquire-inverted` saem, entra
  `held-recheck-relaxed-load` (o `fetch_or` trocado por `load` relaxado).
- **Fora do pedido, no mesmo commit.** O `cache_hooks.cpp` não compilava desde `9126e6a9` (Lote 1: `WriteMemory` e os ganchos
  chamam `NoteUniformWrite`, que o substituto não tinha); acrescentei um `NoteUniformWrite` vazio ao substituto.
- **Verificado.** `gpu-written-lists-harness`: puros 98 casos (63 096 960 asserções) x 6 execuções, ganchos 23 casos
  (583 413) x 6 (`-O2` e ASan+UBSan, declarada e sementes 11 e 12). Mutantes: 5 de `hooks_mutants.py` mortos (o
  `held-recheck-relaxed-load` morre só no litmus, `cache_hooks.cpp:1193`); 5 `any-synchronized-*` de `mutants.py` mortos,
  controle 0/12. `list-diag-harness` 3 builds x 2 grãos, 137 casos, os 3 `[!shouldfail]` falham como esperado.
  `policy-harness` 124 casos (1917), 6 execuções. `msvc-check` 0 achados.
- **Não rodou:** Windows, jogo, A/B do `mirror` (EXP35-D1 segue aberto: só reabre com medida acima de 1 ms no FE);
  a bateria inteira de mutantes (só os que cobrem o código tocado); TSan do litmus (a sonda do revisor em 10.85 é dele).

### 10.88 Relato: Lote 2 dos forks, dois experimentos e seis exatos (codador, 2026-11-29; `f58dce86..6b73ef2c`, sobre `2fcb64bb`)

```text
Item: Lote 2 (perf-ledger.md 6.3). Commits: `2fcb64bb..6b73ef2c` (9 commits). Relato: `critical-path-study.md` 10.88.
Harnesses: gpu-written-lists-harness (blocos extraídos de texture_cache.h): todas as execuções passaram, ganchos 23 casos / 583 413 x 6; range_map (src/tests/common/range_map.cpp + aleatório contra modelo plano, fora do repo): 2 casos / 10 200 871 asserções.
Mutações: 1 de 1 derrubada (range_map, primeiro valor lido do nó errado); nenhum teste novo no repositório.
msvc-check: 8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: host_memory.cpp (ramo Windows), vk_rasterizer.cpp, vk_scheduler.h, core/memory.cpp, texture_cache.h/util.cpp no emulador.
Só o Windows confirma: EDEN_SUBMIT_RP_HALF e EDEN_PROTECT_UNLOCKED (ganho e imagem), restauração das proteções no Unmap parcial.
Custo esperado: FlushWork (por draw, nos pontos CHECK_MASK, só com a chave) e Protect (só com a chave) em Ocarina e FE; os exatos fora do caminho por draw, salvo InternalMap (menos buscas).
Lacunas locais decididas: contagem por LogBudget (total na linha) em vez de sinal de [Health], para não mudar o relatório.
Parei por: fim da entrega.
```

- `EDEN_SUBMIT_RP_HALF` (`vk_rasterizer.cpp:4998`, `Scheduler::AtRenderPassBoundary`): metade do período nativo (63 de 127),
  só nos pontos `CHECK_MASK`, só sem pacote da Render pendente, sem render pass aberto e sem clear adiado; não usa o
  `RenderTargetsDirty` do Lichii (submeteria dentro de render pass aberto).
- `Protect` (`host_memory.cpp:234`, `:383`, `:411`): (a) exato, sem chave; (b) `EDEN_PROTECT_UNLOCKED=1`, contadores
  logados quando quedas ao lock mais refeitos chegam a potência de dois.
- `InternalMap` (`range_map.h:101`): fim em `end()` conferido antes de desreferenciar (o antigo lia `begin()` de mapa vazio).
- Robustez: `texture_cache_base.h:714`, `texture_cache.h:1914`, `util.cpp:862`, `texture_cache.h:3044`, `memory.cpp:799`/`:828`
  (orçamento por direção, 64 primeiras e potências de dois). `texture_cache.h` está em LF no `dev` (não CRLF); preservado.
- Fora: linha em `env-switches.md` das duas chaves (experimento, `AGENTS.md` 4.1); entra na promoção se ganhar ≥ 1 ms.

### 10.89 Relato do testador: Lote 2 dos forks (`EDEN_SUBMIT_RP_HALF=1 EDEN_PROTECT_UNLOCKED=1`) e o piscar na mesma build (`fb6440fb`, 2026-11-29)
- **Estado:** medido. Logs `099a7e9`. Build `Release` `fb6440fb`, uma instância, perfil `medio`; braço com chave digitado `medio EDEN_SUBMIT_RP_HALF=1 EDEN_PROTECT_UNLOCKED=1`, partidas alternadas; janela `quit` −36 a −6 s (varredura: marcador `status` +5 a +35 s).
- **Anúncios no braço com chave** (os 5 logs `custom`): `EDEN_SUBMIT_RP_HALF: native submit at render pass boundaries from half the period` e `EDEN_PROTECT_UNLOCKED: Protect inside one view without the placeholder lock`, com a contagem `NoteProtect` (`unlocked` / `fell back to the lock` / `redone after a split unmap`).
- **Ressalva:** as duas primeiras partidas do FE (`235300` medio, `235423` chave) pararam fora da praça (menu do título e mapa do mundo; 0 draws na janela) e ficam fora; o par foi repetido no fim (`000611`, `000735`).

| Jogo | Braço | Quadro médio (2 partidas) | `1% low` | `>40 ms/min` | draws/quadro |
| --- | --- | --- | --- | --- | --- |
| Ocarina (sacada) | `medio` | 40,1 / 37,4 ms | 20,9 / 21,4 | 662 / 216 | 15 / 16 |
| Ocarina (sacada) | chave | 37,7 / 39,1 ms | 16,4 / 20,4 | 218 / 450 | 16 / 15 |
| FE (praça) | `medio` | 34,6 / 34,6 ms | 20,1 / 22,7 | 52 / 32 | 14 / 13 |
| FE (praça) | chave | 34,8 / 34,8 ms | 20,3 / 20,1 | 60 / 72 | 13 / 12 |

- **Médias:** Ocarina 38,8 (`medio`) contra 38,4 ms (chave), com ruído entre partidas do mesmo braço de 2,7 e 1,4 ms; FE 34,6 contra 34,8 ms, ruído 0,0. Nenhuma diferença acima do ruído na janela. A chave teve uma parada acima de 100 ms no Ocarina (`235127`) e as janelas têm menos de 1000 quadros (o `1% low` repousa em 8 a 9 quadros).
- **Piscar, sem chave** (`macro_query_reads=exact` padrão): `oot-flicker-sweep.json` 38,9 ms (esperado ~38), nenhum dos 8 prints pisca; `oot-sign.json` 21,7 ms (esperado ~20), `1% low` 34,6, print na placa sem estouro.
- **Imagem a olho:** certa nos prints do Ocarina e do FE em todos os braços válidos.

### 10.90 Leitura de `10.89` (planejador, 2026-11-29; sobre `11e3ca5b`)

- **Piscar: resolvido** com `macro_query_reads=exact` padrão; conferido sem piscar nas duas rotas (38,9 e 21,7 ms).
- **Lote 2: as duas chaves saem** (`27f0bcbd`, `3cc80f25`): sem diferença acima do ruído (Ocarina 38,8 → 38,4 ms, ruído
  2,7; FE 34,6 → 34,8, ruído 0,0). O contador `split_unmap_seq`, que só servia ao caminho sem trava, saiu junto. Ficam as
  partes exatas do lote. `msvc-check` (base `11e3ca5b`): 3 arquivos, 0 achados.


### 10.91 Próximos dois cortes na thread de trás (usuário e planejador, 2026-11-29; sobre `aa23195b`)

Desenho do usuário, a partir dos logs embaixo da sacada (`10.83`) e do perfil (`9.5`); experimentos baratos (`AGENTS.md`
4.1). Régua: imagem igual ao `exact` na varredura e na placa, e ganho repetível ≥ 1 ms acima do ruído embaixo da sacada.

1. **A leitura `exact` sem esperar a Render inteira** (`EDEN_REPORT_VERSION_READ=1`). Com `exact`, os catch-ups em
   `memory flush` sobem de ~500 para ~19.500/s e a espera ali de ~24 para ~78 ms/s; ~60 mil reports e resets/s passam a
   rodar na trás (contra ~4,5 mil com `stale`); o `Finish` da trás fica em 0. Experimento: rastrear o report por faixa
   e versão; a macro lê os dois valores de 64 bits em `+0` e `+16`. Se as versões que ela precisa já foram publicadas e
   nenhuma escrita posterior tocou os bytes, a leitura segue direto; com produtor pendente, espera só o pacote dele e a
   publicação do valor; remap, sobreposição ou origem incerta caem no `exact` de hoje. O dado-chave é a taxa de acerto:
   os ~98% de "report não pousou" do `=2` (`10.83`) vinham de uma marca persistente por página, que fica ligada depois
   que o report pousa (`RasterizerVulkan::FlushRegion`, `MacroQueryReadIsStale`, as marcas de report da Render).
2. **O reuso de UBO preservado em dispatch sem escrita** (`EDEN_UBO_KEEP_COMPUTE=1`). A metade de buffers custou
   204,5 ms/s no Ocarina, 43 ms/s em `BindHostGraphicsUniformBuffer`; o reuso (`uniform_keep_reuse=on`) já está ligado,
   mas `UpdateComputeBuffers` invalida todos os UBOs retidos em cada chamada. Experimento: manter a invalidação integral
   em dispatch com escrita ou de efeito incerto e preservar o reuso nos comprovadamente sem escrita; contar as recópias
   de UBO evitadas.
3. **Depois:** `CaptureHandles` numa caminhada só (validar o mapeamento, percorrer os segmentos e traduzir uma vez,
   entregando os intervalos traduzidos à verificação de escrita da GPU). A troca da varredura de constant buffers por
   máscara fica de fora: o E2-1 levou esse corte ao jogo sem ganho de quadro (`10.39`).

### 10.92 Relato: `EDEN_REPORT_VERSION_READ=1`, a leitura `exact` pela versão do report (codador, 2026-11-29; `f87613ed..a945ef7c`)

- **Estado:** entregue (experimento, `AGENTS.md` 4.1; desligado por padrão). Pedido: 10.91 item 1.
- **Onde o report é publicado (verificado):** `query_cache.h:257-273` (`FinishCounterReport`, o `write`), na thread de R
  para o report final na criação (publicação cedo, durante o `PlayCarried`) e na thread das fences para o diferido (sob o
  `cache_mutex`, 7.5.13); o `Payload` em `query_cache.h:404-414`, em R. A versão sobe ali, depois do `memcpy`, por
  `fetch-max` com `release` num atômico por faixa de 16 B (`report_versions.h`, `Table::Publish`); sem trava.
- **Como a frente sabe a versão:** E carimba o report ao aceitá-lo (`TryPostQuery`, `NotePosted`; a versão vai no
  `CarriedOp`, R a põe no `QueryBase` por `PlayingScope`). Etiqueta, versão postada e pacote ficam só com E; a leitura
  (`TryReportVersionRead`, chamada em `FlushRegion` dentro do `MacroQueryReadScope`) lê a publicada com `acquire`.
  Versões globais e crescentes: um pouso atrasado de report velho não faz o novo parecer pousado.
- **Decisão por leitura:** as condições do `stale` (`DecideMacroQueryRead`, com `any_query` respondido pela versão)
  ou `exact`; faixa sem etiqueta (report desalinhado, rodado fora de pacote postado, faixa de WFI: `Forget`) ou mais de
  4 faixas: `exact`; versão pousada: direto; pendente: o pacote dele (sai da lista de carregados agora, ou roda em E com
  R parado) e confere de novo; não pousou (report diferido esperando a fence): `exact`. As marcas de alvo de render
  passam a ser alimentadas também com a chave.
- **Contadores** (linha `Render thread`, com estatísticas): `report_version_read: direct`, `packet-only waits` (com
  ms/s), `exact (others may write, untracked, not landed after its packet)`.
- **Hipótese a medir:** se o report da `0x142` for diferido (fence), a maior parte cai em `not landed` e não há ganho.
- **Interferência e custo desligado:** com a chave desligada, um `bool` por report e por leitura de macro, e 4 B a mais
  no `QueryBase`; ligada, as marcas de alvo por draw (as do `stale`).

```text
Item: 10.91 item 1. Commits: `f87613ed..a945ef7c` (1 commit de código). Relato: `critical-path-study.md` 10.92.
Harnesses: query-publication-harness todas passaram (16 casos/179 asserções x9; 12 casos/848-918 x9); frame-stats-harness 3 builds, 561 casos/6.008.454 asserções; back-stats-harness 48 casos x6; stats_sites 0.
Mutações: nenhuma (sem teste novo; experimento).
msvc-check: 7 file(s): 7 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: vk_rasterizer.cpp, back_thread_stats.cpp (msvc-check os verificou).
Só o Windows confirma: imagem sem piscar com a chave, taxa direta e ganho embaixo da sacada.
Custo esperado: por report e por leitura de macro com a chave; marcas de alvo por draw; Ocarina, a medir.
Lacunas locais decididas: `CarriedFlush::Drain` para o pacote só de carregados da espera; versões de 32 bits (alias após 2^31 posts sem tocar a faixa, declarado).
Parei por: fim da entrega.
```

### 10.93 Relato: `EDEN_UBO_KEEP_COMPUTE=1`, o reuso de UBO preservado em dispatch sem escrita (codador, 2026-11-29; `b01522b9`)

- **Estado:** entregue (experimento, `AGENTS.md` 4.1; desligado por padrão). Pedido: 10.91 item 2.
- **O que a invalidação protege (verificado):** o reuso afirma que a fatia de stream do slot ainda tem os bytes da
  memória convidada em `addr` (`RebindKeptUniform`, `vk_buffer_cache.h`; conferido só no mesmo buffer de comandos). As
  escritas da CPU, do DMA, de comando e as remoções chegam a `NoteUniformWrite`; troca de quadro, canal, mapa e escrita
  quieta perdida invalidam tudo. O que sobra é a escrita da GPU que a guarda do fast-UBO (`IsRegionGpuModified`) não vê:
  imagem, memória global, storage. Um dispatch que não declara nenhuma escrita não muda esses bytes; o binding de UBO do
  próprio compute usa a fatia do estágio 0 sem chave de reuso (`buffer_cache.h`, `BindHostComputeUniformBuffers`).
- **De onde vem "sem escrita":** `BufferCache::ClassifyComputeWrites` (`buffer_cache_base.h`) sobre o `Shader::Info` do
  pipeline, chamada em `ComputePipeline::Configure` (`vk_compute_pipeline.cpp`) antes de `UpdateComputeBuffers`:
  `StorageBufferDescriptor::is_written` (`global_memory_to_storage_buffer_pass.cpp:145`, `writes` inclui atômicos,
  `global_memory_opcodes.h:170`); `is_written` de imagem e de image buffer (`texture_pass.cpp:1002`, atômico conta como
  escrita) e `uses_atomic_image_u32`; `stores_global_memory` (`collect_shader_info_pass.cpp:426`, lojas e atômicos
  globais), `uses_global_atomics`, `uses_global_subword_write`, `native_global_bounds` (ponteiro escolhido em execução).
  Qualquer um deles, ou dispatch sem classificação (OpenGL, chave desligada): invalidação integral de hoje.
- **Contadores** (linha `[UniformKeep] EDEN_UBO_KEEP_COMPUTE=1` a cada 600 quadros, acumulados; só dispatches com reuso
  vivo): `preserved`, `invalidated` por `storage-write`/`image-write`/`global-write`/`unclassified`, `avoided UBO copies`
  (rebinds de um reuso que atravessou um dispatch preservado).
- **Interferência e custo desligado:** um `bool` estático lido por dispatch e por quadro; ligada, a classificação por
  dispatch (laço curto nos descritores) e um laço nos 5x18 slots ao preservar.

```text
Item: 10.91 item 2. Commits: `b01522b9` (1 commit de código). Relato: `critical-path-study.md` 10.93.
Harnesses: gpu-written-lists-harness todas passaram (98 casos/63.096.960 asserções x5; ganchos 23 casos/583.413 x6); stats_sites 0.
Mutações: nenhuma (sem teste novo; experimento).
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: buffer_cache.h no emulador, vk_compute_pipeline.cpp (msvc-check os verificou).
Só o Windows confirma: imagem sem piscar com a chave, contagem de preservados e ganho embaixo da sacada e no FE.
Custo esperado: classificação por dispatch com a chave; Ocarina e FE, a medir.
Lacunas locais decididas: storage escrito invalida mesmo sem sobreposição com o UBO (conservador, primeira versão).
Parei por: fim da entrega.
```

### 10.94 Relato do testador: `EDEN_REPORT_VERSION_READ=1` (10.92) e `EDEN_UBO_KEEP_COMPUTE=1` (10.93) (`9752f776`, 2026-11-29)
- **Estado:** medido. Logs `15d3a9f`. Build `Release` `9752f776`, uma instância, perfil `medio`; braços alternados na mesma sessão, `medio` comum aos dois experimentos; janela `quit` −36 a −6 s. Anúncios no log: `[RenderThread] EDEN_REPORT_VERSION_READ=1` e `[UniformKeep] EDEN_UBO_KEEP_COMPUTE=1` nos braços com chave.
- **Não rodado:** `oot-flicker-sweep.json` e `oot-sign.json` com as chaves; o usuário (2026-11-29) dispensou a placa, com o piscar dado como resolvido.

| Jogo | Braço | Quadro médio (2 partidas) | `1% low` | `>40 ms/min` | draws/quadro |
| --- | --- | --- | --- | --- | --- |
| Ocarina (sacada) | `medio` | 39,4 / 38,6 ms | 21,6 / 21,0 | 530 / 362 | 16 / 16 |
| Ocarina (sacada) | `REPORT_VERSION_READ=1` | 38,3 / 38,5 ms | 21,4 / 21,0 | 302 / 328 | 16 / 16 |
| Ocarina (sacada) | `UBO_KEEP_COMPUTE=1` | 39,1 / 39,3 ms | 20,5 / 21,1 | 440 / 581 | 15 / 14 |
| FE (praça) | `medio` | 34,8 / 34,9 ms | 22,7 / 21,3 | 68 / 60 | 14 / 13 |
| FE (praça) | `UBO_KEEP_COMPUTE=1` | 34,9 / 34,9 ms | 20,3 / 20,8 | 74 / 78 | 14 / 14 |

- **`report_version_read`** (Ocarina, fim da partida 2): `direct (version landed)` 0/s, `packet-only waits` 0/s, `exact`: `others may write` 3/s, `untracked` 29.004/s, `not landed after its packet` 0/s. O caminho novo não foi tomado: toda leitura caiu no `exact` por `untracked`.
- **`[UniformKeep]`** (último relatório): Ocarina `preserved=0`, invalidados `storage-write=7023`, `image-write=0`, `avoided UBO copies=0`; FE `preserved=0`, `storage-write=11`, `image-write=1035`, `avoided UBO copies=0`. Nenhuma fatia preservada nos dois jogos.
- **Médias:** Ocarina 39,0 (`medio`), 38,4 (`REPORT_VERSION_READ`), 39,2 ms (`UBO_KEEP`), ruído entre partidas do `medio` 0,8 ms; FE 34,85 contra 34,9 ms. Nenhuma diferença acima do ruído na janela, coerente com os contadores em zero. Janelas com menos de 1000 quadros. Imagem certa nos prints da parada no save.

### 10.95 Desenho: spans de draw por thread (planejador, 2026-11-29; achado do usuário sobre `3e50d896`)

- **Defeito (verificado):** `draw_thread` é um global único (`back_thread_stats.cpp:95`); `Mark` (`back_thread_stats.h:1137`)
  soma `now - draw_thread.last` e grava `last` sem trava. Com `render_thread=on`, `TryPostDraw` carimba o início em `E`
  (`vk_rasterizer.cpp:1875`) e a metade de `R` (`PlayDraw`, `:2512`, em `ConfigureSplitImpl`) chama `Mark` no mesmo
  estado, sem início próprio: corrida de dados (5.2) e tempo de `E` atribuído a baldes de `R`. O usuário reproduziu com o
  `Mark` real: 50 ms de espera de `E` caíram em `Handles` de `R`. Lacunas: `CaptureHandles` (`:1942`) fica dentro de
  `post entry`; `LockWait` só em `PrepareDraw`, fora das aquisições de `TryPostDraw` e `PlayDraw`.
- **Retirada:** números de span medidos com `render_thread=on` (por exemplo `findings.md`, Lote 2, `stage buffers`)
  valem como hipótese até a correção; `FrameStats` (cadência) e os perfis de CPU não passam por `Mark`.
- **Desenho:** (1) estado de span por thread: `Mark` escreve num coletor `thread_local` (o de `E` continua sendo
  `draw_thread`; `R` tem o seu); (2) `PlayDraw` carimba o início da metade de `R` quando `SpanProbes()`; (3) `R` soma o
  coletor em atômicos de `Shared` (relaxado) no fim de cada pacote tocado, e o relatório de `E` os toma; (4) a linha de
  spans ganha o segmento `on R` com os mesmos nomes, e a de `E` diz `on E`; a divisão de texturas de V10.3 fica só
  em `E`, dito no comentário; (5) span próprio para `CaptureHandles` no caminho postado e `LockWait` nas aquisições
  principais de `TryPostDraw` e `PlayDraw`; (6) `perf_report` lê os dois formatos. Custo só com `SpanProbes()`.
- **Teste:** caso no `back-stats-harness` com duas threads e o `Mark` real: `E` espera 50 ms antes de `R` tocar; o
  span de `R` fica abaixo de 5 ms. Mutante: `R` escrevendo no coletor de `E` tem de morrer. Classe: contrato (estado
  entre threads); revisão do diff.
- **Derrubaria:** o `R` não ser a única outra thread a chamar `Mark` (conferir todos os chamadores).

### 10.96 Relato: spans de draw por thread (codador, 2026-11-29; `711cf2c7..6370dc6a`)

```text
Item: 10.95. Commits: `711cf2c7..6370dc6a` (3 commits). Relato: `critical-path-study.md` 10.96.
Harnesses: back-stats-harness: 49 casos / 1289 asserções, O2 e ASan+UBSan, ordem declarada e seeds 11 e 12 (6 execuções); frame-stats-harness: 561 casos / 6008454 asserções, 3 execuções; test_perf_report: 67 casos; stats_sites --check: 127 sítios, 0 problemas.
Mutações: 3 de 3 derrubadas por asserção (`r-writes-e-collector`, `mark-not-gated`, `prepare-end-is-last-span`); controle 0 de 49.
msvc-check: 4 file(s): 4 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: nenhum (os dois .cpp do Vulkan só pelo msvc-check).
Só o Windows confirma: a linha `on E: ...; on R: ...` num log real com `render_thread=on` e nível médio.
Custo esperado: só com `SpanProbes()`: por draw, uma leitura do ponteiro `thread_local` em cada `Mark`; por pacote postado, dois carimbos, duas escritas `thread_local` e um `fetch_add` relaxado por balde tocado (`RenderSpans`). Desligado: o teste de `probe_lines` de sempre e o ponteiro não é lido.
Lacunas locais decididas: coletor como base de `DrawThread` (`SpanCollector`), ponteiro `span_collector` e escopo `RenderSpans` em `back_thread_stats.h`; o coletor de `R` vive na pilha de `PlayDraw` e é somado em `shared.render_spans` no fim; baldes de `R`: `post entry` (entrada, view, carried), `query prepare`, `lock wait`, o resto da metade nos baldes de `ConfigureSplitImpl` e `tail` (estados dinâmicos até a submissão).
Parei por: fim da entrega.
```

- Chamadores conferidos (verificado): `Mark` só em `PrepareDraw`, `TryPostDraw`, `PlayDraw`, `ConfigureImpl`, `ConfigureSplitImpl` e `ConfigureDraw`; rodam em `E`, ou em `R` num draw emprestado (com `E` parado, `render_thread.h:49`), ou em `R` na metade postada. O ajudante de `draw_sides=parallel` está aposentado (`vk_graphics_pipeline.cpp:1740`). Nenhuma terceira thread.
- O draw emprestado em `R` continua escrevendo em `draw_thread` (o ponteiro só muda dentro de `PlayDraw`); `Post` rodado no lugar, sem `R`, conta a metade como `on R` (serial, sem corrida).
- Fora do desenho, não mexido: outros campos de `draw_thread` escritos pela metade de `R` (`pipeline_helper.h:539`, `vk_descriptor_buffer.cpp:111`, `ConfigureDraw`). Os de `descriptors` nível cheio fazem o draw ser emprestado (`vk_rasterizer.cpp:1884`; verificado); os contadores de download de tabela (`vk_graphics_pipeline.cpp:967`, `textures` médio) não passam por esse filtro: chegar a eles na metade postada é hipótese.
- `measure_table_split` ganhou `phase != RHalf` além do comentário: com a sonda ligada o draw já é emprestado, então não muda o que roda hoje.
### 10.97 Decisão: `EDEN_UBO_KEEP_COMPUTE` apagado; `EDEN_REPORT_VERSION_READ` ganha um delta (planejador, 2026-11-29; ok do usuário)

- **`UBO_KEEP_COMPUTE`:** `preserved=0` nos dois jogos (`10.94`): todo dispatch invalida por `storage-write` (Ocarina)
  ou `image-write` (FE). Revertido (`b01522b9`); `uniform_keep_reuse` (Lote 1) fica como está.
- **`REPORT_VERSION_READ`:** `direct` 0, `untracked` 29.004/s. Delta, depois dos spans (`10.95`): o `untracked` dividido
  pelos motivos (report desalinhado, report fora de pacote postado, faixa de WFI, mais de 4 faixas) e o dominante
  fechado; se ainda não engatar, apaga-se. Derrubaria: o dominante ser um caso em que a versão não pode valer.

### 10.98 Relato: `untracked` do `EDEN_REPORT_VERSION_READ` dividido por motivo (codador, 2026-11-29; `a4493213`)

- **Estado:** entregue (experimento, `AGENTS.md` 4.1; desligado por padrão, anúncio de 10.92 sem mudança). Pedido: 10.97.
- **Caminhos até `Untracked` (verificado):** `Table::Find` (`report_versions.h`) com faixa de mais de 4 grânulos
  (`more than 4 granules`), ou com um grânulo cuja etiqueta não é a dele; aí vale o motivo do último `Forget` daquele
  grânulo: `NotePosted` desalinhado (`misaligned`), `Query`/`QueryAtDevice` fora de pacote, no lugar ou emprestado
  (`outside a posted packet`), a faixa do WFI (`WFI`); sem `Forget` registrado, ou fatia tomada por outro endereço
  (4096 fatias com hash): `never stamped or evicted`; `size == 0`: `other`.
- **Candidato dominante (hipótese, não fechado):** `WFI`. As faixas do WFI são as **páginas** de 4 KiB de todo report
  desde o WFI anterior (`render_view.h:1145`, `WfiSyncPages`; `vk_rasterizer.cpp:4576`, `Coalesce`), e o `Forget` em
  `vk_rasterizer.cpp:4631` apaga a etiqueta de cada report postado nessas páginas a cada WFI; a leitura seguinte, até o
  próximo report, cai em `untracked`. Segundo candidato: `outside a posted packet`, pois só o `ZPassPixelCount64` é
  postado (`render_view.h:1142`); payload e outros tipos rodam no lugar e esquecem o grânulo (`vk_rasterizer.cpp:3527`).
- **Por que não fechado:** valer a versão no WFI pede saber que o WFI só regrava nos bytes do grânulo o valor do próprio
  report (as escritas de `WfiDestinationOperation`); a leitura não dá essa certeza. Derrubaria: a linha no Windows mostrar
  outro motivo dominante.
- **Custo:** só com a chave; 16 B a mais por fatia (E) e um contador por leitura `untracked` com estatísticas.

```text
Item: 10.97 (delta de 10.91 item 1). Commits: `a4493213` (1 commit de código). Relato: `critical-path-study.md` 10.98.
Harnesses: back-stats-harness 49 casos/1289 asserções x6; query-publication-harness 16 casos/179 x9 e 12 casos/848-903 x9; fence.sh 16 casos/179 x9; stats_sites 127 sítios, 0.
Mutações: nenhuma (sem teste novo; experimento).
msvc-check: 2 file(s): 2 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: vk_rasterizer.cpp (msvc-check o verificou).
Só o Windows confirma: o motivo dominante na linha `Render thread`; imagem sem piscar com a chave.
Custo esperado: por report e por leitura de macro, só com a chave; Ocarina.
Lacunas locais decididas: o `Forget` grava o motivo também em grânulo sem etiqueta; na limpeza total, só nas etiquetadas.
Parei por: fim da entrega (peça 2 sem certeza).
```

### 10.99 Relato do testador: delta do `EDEN_REPORT_VERSION_READ` (10.98) e os spans `on E` / `on R` (10.96) (`2bddcfa4`, 2026-11-29)
- **Estado:** medido. Logs `b0b99f7`. Build `Release` `2bddcfa4`, uma instância, Ocarina embaixo da sacada, `medio` contra `medio EDEN_REPORT_VERSION_READ=1`, duas partidas por braço, alternadas; janela `quit` −36 a −6 s.
- **Ressalvas:** na 1ª partida `medio` um A da rota se perdeu na lista de saves; o testador deu dois A pelo servidor (Load), antes do `wait_stable`, então a janela não foi tocada. Não rodados: `oot-flicker-sweep.json` e `oot-sign.json` com a chave (o usuário dispensou a placa em 2026-11-29, com o piscar dado como resolvido).

| Braço | Quadro médio (2 partidas) | `1% low` | `>40 ms/min` | draws/quadro |
| --- | --- | --- | --- | --- |
| `medio` | 38,3 / 38,6 ms | 22,0 / 20,6 | 274 / 412 | 2656 / 2617 |
| `REPORT_VERSION_READ=1` | 38,4 / 39,6 ms | 21,0 / 20,6 | 304 / 618 | 2607 / 2652 |

- **`report_version_read`** (as duas partidas com chave, por segundo): `direct` 0, `packet-only waits` 0, `exact`: `others may write` 4, `untracked` 29.519 / 29.159, dos quais `never stamped or evicted` 29.454 / 29.090, `outside a posted packet` 36 / 38, `WFI` 29 / 31, `misaligned` 0, `more than 4 granules` 0, `other` 0; `not landed after its packet` 0.
- **Spans** (`medio`, a linha `Back thread draw spans` traz `on E:` e `on R:`; 5 maiores, % do tempo de parede, partidas 1 / 2):
  - `on E`: `stage buffers` 9,3 / 9,1; `post entry` 7,0 / 7,0; `buffers` 5,4 / 5,5; `capture handles` 4,1 / 4,0; `storage bind` 1,7 / 1,7.
  - `on R`: `handles` 5,0 / 4,8; `resolve` 4,4 / 4,1; `push images` 2,9 / 2,9; `post entry` 2,8 / 2,7; `post configure` 2,5 / 2,5.
- **Médias:** 38,45 (`medio`) contra 39,0 ms (chave), ruído entre partidas do mesmo braço 0,3 e 1,2 ms; sem diferença acima do ruído, com o caminho direto em 0. Janelas com menos de 1000 quadros. Imagem certa na parada no save.

### 10.100 Leitura do 10.99 e corte seguinte (planejador, 2026-11-29; `39bad3bb`)

- **`REPORT_VERSION_READ`:** 99,8% do `untracked` é `never stamped or evicted` (29.454 / 29.090 por segundo); o `WFI`
  (29/s) e o `outside a posted packet` (36/s) caem como candidatos (hipótese de 10.98, **retirada**). O balde junta
  duas causas com correções diferentes: tabela de 4.096 slots cheia (a leitura acha o slot com o carimbo de outro
  grânulo) e endereço que nenhum report postado carimba (o macro lê o que outro caminho escreve). `39bad3bb` as separa:
  `never stamped` e `evicted by another granule`. Decide: `evicted` dominante → tabela maior ou chave por
  endereço; `never stamped` dominante → achar quem escreve ali; se for algo sem versão possível, apaga-se a chave.
- **Spans limpos (10.96):** em `E`, `stage buffers` 9,3% da parede, `post entry` 7,0%, `buffers` 5,4%,
  `capture handles` 4,1%; em `R`, `handles` 5,0%, `resolve` 4,4%, `push images` 2,9%. A preparação de buffers em
  `E` volta a medido (2 partidas); `capture handles` em `E` é o alvo de 10.91 item 3.

### 10.101 Relato do testador: `untracked` com `never stamped` e `evicted` separados (`44fc5e81`, 2026-11-29)
- **Estado:** medido. Logs `d3a3f01`. Build `Release` `44fc5e81`, uma partida `medio EDEN_REPORT_VERSION_READ=1`, Ocarina embaixo da sacada, sem braço `medio` (o handoff pede uma só).
- **`report_version_read`** (os três últimos relatórios, por segundo): `direct` 0, `packet-only waits` 0; `exact`: `others may write` 3; `untracked` 26.087 / 26.445 / 26.755, dos quais `evicted by another granule` 25.052 / 25.202 / 25.621, `never stamped` 1.003 / 1.200 / 1.096, `outside a posted packet` 25 / 27 / 22, `WFI` 7 / 16 / 15, `misaligned` 0, `more than 4 granules` 0, `other` 0; `not landed after its packet` 0.
- **Quadro** (janela `quit` −36 a −6 s, 708 quadros): média 42,3 ms, `1% low` 19,4, `>40 ms/min` 1159. Partida única, sem `medio` no mesmo dia; não comparável como delta (em 10.99 o mesmo braço deu 38,4 / 39,6 ms).
- Imagem certa na parada no save.

### 10.102 Leitura do 10.101 e corte seguinte (planejador, 2026-11-29; `fb5d2276`)

- **Leitura:** `evicted by another granule` é 96% do `untracked` (cerca de 25.000/s); `never stamped` cerca de 1.100/s.
  A tabela de 4.096 slots (64 KiB de grânulos) não segura os reports até o macro lê-los (hipótese: os de mais ou
  menos um quadro a sobrescrevem). `fb5d2276`: 65.536 slots e o hash `g ^ (g >> 16)`, cerca de 2,6 MiB, só com a chave.
- **Custo novo, só com a chave:** um `Forget` de faixa entre 64 KiB e 1 MiB percorre até 65.536 grânulos (antes limpava
  4.096 slots).
- **Decide:** `evicted` cai e `direct` sobe → A/B de duas partidas por braço, com as rotas de flicker; `evicted`
  cai e `direct` fica em 0 → a causa está em outro lugar (o `published`, ou o pacote), relato antes de mais código;
  `evicted` não cai → o hash, não o tamanho.

### 10.103 Relato do testador: `EDEN_REPORT_VERSION_READ=1` com a tabela de 65.536 slots (`d22effc1`, 2026-11-29)
- **Estado:** medido. Logs `6fe9245`. Build `Release` `d22effc1`, uma partida `medio EDEN_REPORT_VERSION_READ=1`, Ocarina embaixo da sacada.
- **`report_version_read`** (três relatórios do fim, por segundo): `direct` **0**, `packet-only waits` 0; `exact`: `others may write` 2 a 4; `untracked` 25.411 / 25.859 / 25.381, dos quais `evicted by another granule` 12.876 / 13.487 / 13.214, `WFI` 8.809 / 8.679 / 8.606, `never stamped` 3.576 / 3.572 / 3.381, `outside a posted packet` 150 / 122 / 179, `misaligned` 0, `more than 4 granules` 0, `other` 0; `not landed after its packet` 0.
- **Contra 10.101 (tabela menor, uma partida):** `evicted` cai de ~25.300 para ~13.200/s; `WFI` sobe de ~13 para ~8.700/s e `never stamped` de ~1.100 para ~3.500/s; o total do `untracked` fica em ~25.500/s.
- **Quadro** (janela `quit` −36 a −6 s, 677 quadros): média 44,3 ms, `1% low` 18,8, `>40 ms/min` 1336. Partida única sem `medio`; não é delta.
- Imagem certa na parada no save. Como o `direct` ficou em zero, as rotas de flicker não rodaram (o handoff só as pede com `direct` > 0).

### 10.104 Decisão: `EDEN_REPORT_VERSION_READ` apagado (planejador, 2026-11-29; `a39d214f`; regra de 10.97)

- **Evidência:** `direct` 0 em 10.94, 10.99, 10.101 e 10.103. Com a tabela 16 vezes maior, o `untracked` fica em
  ~25.500/s: `evicted` cai de ~25.300 para ~13.200/s, e o que sai dele reaparece como `WFI` (~8.700/s) e
  `never stamped` (~3.500/s). O macro lê reports que um WFI ou muitos reports depois já apagaram da tabela; versão
  por grânulo, guardada no `E`, não cobre esse padrão de leitura (hipótese do porquê, medida a contagem).
- **Custo à parte:** as partidas com a chave deram 42,3 e 44,3 ms contra 38,4–39,6 ms do `medio` em 10.99 (dias e
  partidas diferentes, sem braço no mesmo dia; não é delta medido).
- **Para o Neon (recuperar os ~5 ms do `exact`, 10.84):** o `exact` espera a `R` porque o valor do report só existe
  lá; os números acima pedem algo que não dependa da etiqueta do `E` sobreviver ao WFI (por exemplo o valor publicado
  pela `R` por endereço, com o WFI como fronteira). Derrubaria: um log em que o macro leia sobretudo reports do
  mesmo quadro e ainda assim caia em `evicted`.

### 10.105 Parecer do lote sobre `eadbcb81` (revisor, 2026-11-29)

**Veredito:** partes sem chave, spans e três reverts aprovados. `perf_report` bloqueado. [B] abertos: PERF-REPORT-B1 e PERF-REPORT-B2.

- **[B] PERF-REPORT-B1. Média e cauda contam intervalos diferentes na mesma janela explícita.** A média e o p95
  usam a diferença entre instantes dentro da janela. A cauda inclui também o primeiro intervalo que termina na
  janela, mesmo começando antes dela. Uma sonda com log e CSV consistentes e uma pausa cruzando a abertura de uma
  janela de 12 s deu 590 quadros, 50 FPS e p95 de 20 ms na análise. A cauda da mesma janela deu 591 quadros,
  13 s de duração, média de 45,5 FPS e 1% low de 4,6 FPS. Isso pode inverter um A/B no indicador de jogabilidade.
  Fecha quando média, p95 e cauda usarem o mesmo conjunto de intervalos, com um caso que cruze a borda.
- **[B] PERF-REPORT-B2. O resumo pode aceitar um log cuja checagem de relógio falhou.** Sem linhas de desempenho
  da GPU, a única checagem útil é a da cauda. Numa sonda, o CSV bateu em contagens e durações, mas uma janela estava
  deslocada 1 s. O resumo devolveu sucesso e imprimiu que as oito janelas batiam. A mensagem descartou a rejeição
  do relógio. Fecha quando o resumo mostrar a causa e retornar erro também nesse caso.
- **Spans por thread, aprovados.** A metade postada tem coleta própria. A execução emprestada continua no
  coletor da GPUBack enquanto ela espera. O log real de 10.99 já mostrou os dois grupos. A medida ajuda a
  localizar o custo, mas os percentuais das duas threads se sobrepõem no tempo. Um corte num grupo precisa
  aparecer na espera entre as threads ou no tempo de quadro para demonstrar ganho.
- **[D] Resíduo dos spans.** O caminho postado usa a tabela capturada e evita as rotas de download citadas
  na pré-revisão. A estatística antiga de tabelas iguais ou alteradas, por sua vez, continua somando o resultado
  da Render e da GPUBack em contadores comuns. Isso pode distorcer a linha de texturas, fora dos spans
  separados. Até separar a coleta, essa linha não sustenta conclusão de desempenho com render paralela.
- **Partes sem chave, aprovadas no diff.** O pacote de draw conserva as marcas consumidas pela Render, o
  registro das páginas do WFI conserva o limite e a limpeza, e o slot vazio continua sem segmento.
  **[D]** A busca linear do WFI aumenta com o número de páginas distintas. Os dois mapas reservam juntos
  384 KiB com as chaves desligadas quando há Render, além do estado adicional por operação de query.
  O A/B de uma promoção precisa separar esses custos do ganho da chave que estiver em teste.
- **Reverts aprovados.** P1–P10 voltaram à árvore de `20fb747b`. O revert do UBO restaurou os arquivos
  afetados. A remoção do `REPORT_VERSION_READ` preservou os spans e retirou os três deltas do experimento.
  As quatro rodadas tiveram zero leituras diretas. A tabela maior deslocou recusas para outras causas. O
  próximo desenho precisa atacar a disponibilidade do resultado da query após o WFI, como pede 10.104.

**Rodou:** duas sondas Python com a ferramenta real e pares de log e CSV sintéticos. Conferência de árvores
e leitura dos diffs. **Não rodou:** jogo nem nova rodada Windows. Testes da entrega constam nos relatos.

### 10.106 Relato do testador: as nove chaves das notas de patch no Ocarina e no FE (`fb02184a`, 2026-11-29)
- **Estado:** medido. Logs `5a51230`. Build `Release` `fb02184a`, uma instância, perfil `medio`, `Threads: 16`. Ocarina embaixo da sacada com 60 s parado (rota `ocarina-under-balcony.json` com `sleep_s` 60); FE na praça com 35 s parado (`fe-plaza.json` com `sleep_s` 35, a pedido do usuário). Janela de 30 s até 6 s antes do `quit` (FE: 29 s). Cada braço com chave escreveu a(s) sua(s) linha(s) `(experiment)` (contagem: 1 por chave; `Todas` 9).
- **Ressalvas:**
  - 1ª partida de `EDEN_SAMPLES_UNIFORM_ALIGN=1` sozinha (log `170118`): a abertura não apresentou quadro (`0 of 50 frames were presented within 12 s`), o log termina em ~500 linhas `native_video_decoder.cpp:822 ReleaseImage: native video release of idle image`; os braços seguintes abriram instâncias por cima (até 6 abertas) e foram descartados. Repetido (`12b`): passou normal.
  - O controle final do Ocarina e o 1º controle do FE foram cortados por um `quit` do testador e repetidos (`14b`, `15b`; os cortados ficaram fora).
- **Ocarina** (quadro médio do CSV na janela; back = `back thread: busy`, µs = `back busy per draw`; threads = front / back / render, % da janela):

| # | Braço | Quadro | `1% low` | `>40 ms/min` | back | µs/draw | threads F/B/R |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | controle | 34,7 ms | 23,3 | 20 | 91,0% | 11,89 | 40,9 / 76,3 / 28,4 |
| 2 | `Todas` | 40,5 ms | 15,9 | 799 | 91,7% | 13,89 | 35,0 / 79,5 / 27,5 |
| 3 | controle | 35,4 ms | 24,2 | 20 | 90,9% | 12,15 | 40,1 / 75,0 / 28,4 |
| 4 | conferência (`EXACT_QUERY_FLUSH=verify`, `NATIVE_GROUPED_STORAGE=check`) | 35,7 ms | 24,6 | 14 | 91,5% | 12,41 | 40,0 / 76,4 / 28,3 |
| 5 | `EXACT_QUERY_FLUSH=1` | 32,2 ms | 19,1 | 14 | 89,0% | 10,73 | 44,4 / 78,3 / 35,7 |
| 6 | `EXACT_QUERY_FLUSH=1` + `PAYLOAD_QUERY_NO_CATCHUP=1` | 31,6 ms | 25,0 | 12 | 87,8% | 10,51 | 44,9 / 77,3 / 35,0 |
| 7 | `RENDER_PERIODIC_FLUSH=1` | 35,6 ms | 24,3 | 12 | 92,0% | 12,33 | 41,0 / 75,8 / 29,8 |
| 8 | `UBO_SKIP_CACHE_SIZE=0` | 42,6 ms | 20,1 | 1203 | 93,1% | 15,01 | 32,6 / 77,0 / 23,9 |
| 9 | `UBO_GPU_PAGE_FILTER=1` | 34,7 ms | 24,1 | 20 | 90,4% | 11,87 | 40,8 / 76,0 / 27,4 |
| 10 | `GUARD_PAGE_CACHE=1` | 35,5 ms | 24,6 | 16 | 91,1% | 12,22 | 39,9 / 75,0 / 29,1 |
| 11 | `CAPTURE_FAST=1` | 34,6 ms | 24,4 | 12 | 90,6% | 11,84 | 41,6 / 76,6 / 27,8 |
| 12b | `SAMPLES_UNIFORM_ALIGN=1` | 34,2 ms | 24,7 | 10 | 91,1% | 11,81 | 41,1 / 73,9 / 29,4 |
| 13 | `NATIVE_GROUPED_STORAGE=0` | 35,6 ms | 24,3 | 26 | 91,6% | 12,26 | 40,4 / 75,4 / 28,6 |
| 14b | controle | 35,6 ms | 24,4 | 20 | 91,2% | 12,31 | 40,5 / 75,5 / 28,4 |

- Controles do Ocarina: 34,7 / 35,4 / 35,6 ms (ruído 0,9 ms).
- **Conferência:** `[ExactQueryFlush] VERIFY MISMATCH` 0; última linha `verify: total=999424 clean=363802 (36.4%) blocked(posted=606556 active=24676 tex=4390 buf=0)`. Nenhuma linha `[GroupedStorage]` no log desse braço (nem aviso, nem anúncio do `check`). `[SessionLifecycle]` desse braço: `refused_remaps=4`.
- **FE** (praça):

| Braço | Quadro | `1% low` | `>40 ms/min` | back | µs/draw | threads F/B/R |
| --- | --- | --- | --- | --- | --- | --- |
| controle (15b) | 35,4 ms | 19,2 | 141 | 82,8% | 7,89 | 40,8 / 74,6 / 30,6 |
| `Todas` | 45,3 ms | 14,4 | 808 | 89,2% | 10,85 | 30,9 / 72,7 / 24,3 |
| controle | 35,5 ms | 19,0 | 141 | 82,8% | 7,87 | 39,7 / 74,2 / 30,5 |

- **E1 nos controles** (`[SessionLifecycle]` ao parar): `violations=0`, `refused_remaps=0`, `null_accesses=0` em todos os controles do Ocarina e do FE.
- Uma partida por braço; janelas com menos de 1000 quadros no Ocarina (o `1% low` repousa em 8 a 10 quadros). Imagem não conferida braço a braço (o handoff dispensa).

### 10.107 Relato do testador: `EDEN_EXACT_QUERY_FLUSH=1` e `+ EDEN_PAYLOAD_QUERY_NO_CATCHUP=1` no FE (`fb02184a`, 2026-11-29)
- **Estado:** medido, a pedido do usuário. Logs `9f15fbb`. Mesma build e sessão de 10.106; FE na praça, 35 s parado, janela de 29 s até 6 s antes do `quit`. Duas partidas por braço com chave, alternadas; controle: um novo (`171848`) e os dois de 10.106 (o usuário dispensou mais controles na mesma build). Uma partida com `EXACT_QUERY_FLUSH=1` foi interrompida pelo testador e ficou fora (não salvou log).

| Braço | Quadro | `1% low` | `>40 ms/min` | µs/draw (back) |
| --- | --- | --- | --- | --- |
| controle (`171848`; 10.106: 35,4 / 35,5) | 35,3 ms | 19,2 | 137 | 7,77 |
| `EXACT_QUERY_FLUSH=1` | 35,5 / 35,4 ms | 18,9 / 20,3 | 130 / 170 | 7,93 / 7,99 |
| `EXACT_QUERY_FLUSH=1` + `PAYLOAD_QUERY_NO_CATCHUP=1` | 35,7 / 35,8 ms | 20,0 / 19,3 | 151 / 192 | 7,98 / 8,00 |

- No FE nenhum dos dois braços se afasta do controle além de ~0,5 ms (controles 35,3 a 35,5 ms); no Ocarina (10.106) os mesmos braços deram −3,0 e −3,6 ms. Linhas `(experiment)` presentes (1 e 2).

### 10.108 Leitura de 10.106 e 10.107: as nove chaves das notas de patch (planejador, 2026-11-29; logs `5a51230`, `9f15fbb`)

Controles do Ocarina 34,7 / 35,4 / 35,6 ms (média 35,2, ruído 0,9); do FE 35,3 a 35,5 ms. Uma partida por braço.

| Chave | Ocarina | FE | Decisão |
| --- | --- | --- | --- |
| `EDEN_EXACT_QUERY_FLUSH=1` | 32,2 ms (−3,0) | 35,5 / 35,4 (igual) | **promove**, junto da de baixo |
| `+ EDEN_PAYLOAD_QUERY_NO_CATCHUP=1` | 31,6 ms (−3,6) | 35,7 / 35,8 (igual, até +0,4) | **promove** |
| `EDEN_SAMPLES_UNIFORM_ALIGN=1` | 34,2 (−1,0) | não medido só | fica para o grupo |
| `EDEN_CAPTURE_FAST=1` | 34,6 (−0,6) | não medido só | fica para o grupo |
| `EDEN_UBO_GPU_PAGE_FILTER=1` | 34,7 (−0,5) | não medido só | fica para o grupo |
| `EDEN_RENDER_PERIODIC_FLUSH=1`, `EDEN_GUARD_PAGE_CACHE=1`, `EDEN_NATIVE_GROUPED_STORAGE=0` | 35,6 / 35,5 / 35,6 (zero) | — | **saem** |
| `EDEN_UBO_SKIP_CACHE_SIZE=0` | 42,6 (+7,4) | — | **sai** |

- **Por que o `EXACT_QUERY_FLUSH` rende só no Ocarina (medido, linha `Render thread`):** no controle (`164338`) a trás
  alcança a render 20.419 vezes/s por `memory flush`; com as duas chaves (`164943`), 1.464/s. O FE (`171848`) não tem
  nenhum `memory flush`. O ganho é espera tirada, não trabalho movido. Exatidão: `verify` com 0 divergências em 999 mil
  leituras (36,4% limpas). É a recuperação de 3,6 dos ~5 ms que o `macro_query_reads=exact` custou (10.84).
- **`Todas` ruim (Ocarina 40,5, FE 45,3) não condena o grupo:** a `UBO_SKIP_CACHE_SIZE=0` sozinha custa 7,4 ms no
  Ocarina (hipótese para o FE: a mesma chave). O grupo sem ela não foi medido.
- **O FE mede pouco (usuário, 2026-11-29):** a praça está encostada no teto de 30 FPS do jogo (35,4 ms contra 33,3),
  então só os quadros lentos podem melhorar e "igual" no FE subestima; o usuário vai pôr um mod de 60 FPS, e a
  partir dele o FE ganha uma base nova de comparação.
- **Ressalvas:** o `1% low` de `EXACT_QUERY_FLUSH` sozinho deu 19,1 (8 a 10 quadros na conta); uma abertura de
  `SAMPLES_UNIFORM_ALIGN=1` não apresentou quadro e a repetição passou (instâncias empilhadas pelo testador); o `check`
  de `NATIVE_GROUPED_STORAGE` não escreveu nem o anúncio.
- **Próxima rodada (grupo, `AGENTS.md` 4.1):** três pares alternados de `EXACT_QUERY_FLUSH + PAYLOAD_QUERY_NO_CATCHUP`
  contra as cinco chaves com sinal (as duas mais `SAMPLES_UNIFORM_ALIGN`, `CAPTURE_FAST`, `UBO_GPU_PAGE_FILTER`), no
  Ocarina e no FE: as três pequenas ficam se o grupo render ≥ 1 ms sobre as duas.
- **Rumo de longo prazo (o que as medidas dizem):** os ganhos que ficaram (`trap-early` −7,4, `inline_upload_runs`
  −2,2, este −3,6) tiraram esperas entre threads; os que moveram trabalho (E2-1, E2-3) empataram. O que resta de espera
  da trás pela render com as duas chaves: `query` 1.054/s (11,4 ms/s dormindo, mais o giro), `memory flush` 1.464/s,
  `wait for idle` 902/s; no FE, `lend draw` 320/s (4,1 ms/s) e `blit or copy` 338/s. O caminho é o mesmo do
  `EXACT_QUERY_FLUSH` em cada sítio: a trás só espera quando sabe, por registro exato, que a render tem trabalho
  pendente naquela faixa. Derrubaria: um sítio em que a espera cai e o quadro não acompanha.


### 10.109 Leitura do Fortune's Eden v1.7.6.14, fork do `eden-fefw` 1.12 (planejador, 2026-11-29; `TheSneakyBadger/FEFW-Stable-with-60-FPS-Patch`, `source-v1.7.6.14`, `d7dd85d`)

Por que: o usuário rodou esse fork na máquina dele e a praça do FE deu 43 FPS (23,3 ms) contra 35,4 ms aqui (relato,
uma captura de tela). **Não é o mesmo braço:** lá há modo 60 FPS, FSR 3.1 no lugar do DLSS do jogo, build com PGO,
GPU `Fast` e shaders assíncronos. O código foi lido; nenhum número deles foi medido aqui (os citados são dos
comentários do fork: hipótese). Relato do usuário (2026-11-29): trocar lá entre o DLSS do jogo, o DLSS da NVIDIA e o
FSR não mudou o FPS; o upscaler sai da lista de explicações.

- **Verificado no código deles:** não há thread de render (nenhum `render_thread` nem `render_view` em
  `src/video_core`); são frente e trás (`gpu_split.cpp`). Cada corte tem chave de desligar, e as linhas `Back thread`
  de `EDEN_BACK_THREAD_STATS` são da mesma família das nossas (draws/s, `busy`, us por draw): dá para comparar log
  com log e medir cada corte no binário deles antes de portar.

| Corte deles (chave, padrão ligado) | O que faz | O nosso equivalente |
| --- | --- | --- |
| `EDEN_SPECULATIVE_HANDLES` (`SpeculativeHandleTables`, `vk_graphics_pipeline.cpp`) | tabela de handle escrita pela GPU usada sem esperar depois de 32 downloads iguais; a cópia da GPU é gravada sem esperar e conferida quando fica pronta; download real a cada 2 s; a que muda volta a esperar até sair igual 120 vezes | não temos: `LendReason::HandleTableGpuModified` empresta o draw e faz `Finish`, 27/s no FE, 14,8 ms/s (9.4), ~0,5 ms por quadro direto |
| `EDEN_CPU_WRITE_HOLD` | escrita da CPU em memória de buffer que a GPU não escreveu é segurada sem trava e aplicada em lote | o `EXP35` (`collect-*`, 10.53): a espera do `OnCPUWrite` caiu de ~850 para ~4 ms/s e o quadro do FE não (o lote alcançava a render); apagado |
| `EDEN_CPU_WRITE_FAST` | resposta "segurada" sem `buffer_cache.mutex` | `held_write_answer=mirror` (padrão) |
| `EDEN_MACRO_WRITE_SINK` | escrita de macro em registro que não executa nada vai ao sink, sem `CallMethod` (dizem 9 milhões/s) | blocos de registro: fora por custo, uma partida só (32.164) |
| `EDEN_INLINE_DEFER`, `EDEN_HELD_WRITE_MERGE` | uploads inline avisam os caches depois; faixas da mesma página viram uma (~400 → ~38 por lote) | `inline_upload_runs=run` cobre parte; o resto, a conferir |
| PGO e lista de aquecimento do JIT | build treinado no jogo | fora da régua (usuário) |

- **Leitura para o longo prazo (hipótese):** o desenho deles ficou em duas threads e os ganhos são cortes dentro da
  trás. O nosso acrescentou a render, e o `EXP35` repetiu o padrão de 10.108: a espera some e o quadro não anda,
  porque o corte bate num alcance E→R. A pergunta que decide a direção é de medida: **quanto a render nos dá hoje**.
- **Medidas pedidas (`handoff-tester.md` 1b):** (1) no nosso build, `render_thread=off` contra `on`, pares
  alternados, FE na praça e Ocarina na sacada; (2) no binário deles, na praça, com `EDEN_BACK_THREAD_STATS=1`: padrão
  e uma partida com cada chave em `0` (`SPECULATIVE_HANDLES`, `CPU_WRITE_HOLD`, `MACRO_WRITE_SINK`, `INLINE_DEFER`).
  O corte que não mover o quadro lá não se porta; o que mover entra como experimento 4.1.
- **Tabelas de handle:** experimento barato possível (a trás responde "limpa" para faixa estável e relê de verdade a
  cada 2 s), mas o teto direto no FE é ~0,5 ms por quadro: entra em grupo, não sozinho.
- **Derrubaria:** `render_thread=off` pior que `on` por mais que o ruído nos dois jogos (a render se paga e o caminho
  segue sendo cortar alcances); o binário deles igual com as chaves em `0` (o ganho deles é PGO e configuração).

### 10.110 Releitura do `EXP35` à luz do Fortune's Eden (planejador, 2026-11-29; pedido do usuário; sobre 10.61, 10.65.1, 10.72 e 10.73)

O que o `EXP35` (`held_write_answer=collect-*`, o mesmo corte do `EDEN_CPU_WRITE_HOLD` do fork) mediu, já com o delta
de 10.65.1, contra `mirror` na mesma sessão (10.72):

| Jogo | Quadro | Cauda | Espera do `OnCPUWrite` | `slow writes/s` |
| --- | --- | --- | --- | --- |
| FE, praça | 40,05 e 39,9 contra 39,7 ms (igual) | `1% low` de ~18 para ~21 FPS nas quatro partidas | 845 → 5 e 0 ms/s | 1,1 M → 11,6 M |
| Ocarina | −0,7 a −0,85 ms (ruído 0,7) | `>40 ms/min` de ~117 para 57 e 88 | 116 → 18 e 6 ms/s | 0,8 M → 1,8 M |

- **Por que empatou no FE (medido o par, hipótese o mecanismo):** trocou-se um custo das threads do jogo por outro. Em
  `mirror`, a primeira escrita numa página limpa espera `buffer_cache.mutex` e devolve a página ao caminho rápido; com
  `collect-*` ninguém espera, mas a página fica protegida até o lote seguinte e cada escrita repetida cai no caminho
  lento (×10). A trás estava em ~70% ocupada: no FE o lado do jogo também está no caminho crítico, e os dois custos
  pesam nele.
- **O que a régua de hoje leria diferente:** (1) a cauda decide antes do quadro (`AGENTS.md` 7) e a do FE melhorou nas
  quatro partidas; (2) pela regra de grupo (4.1, 2026-11-29) o −0,7 a −0,85 ms do Ocarina soma; (3) o FE estava
  encostado no teto de 30 FPS, onde "igual" subestima (10.108). **O que não mudou:** o alarme
  `clean pages GPU-modified when applied` deu ~380 (Ocarina) e ~3.280 (FE) por janela, com imagem certa a olho; é
  defeito de coerência aberto e impede o padrão.
- **O que há a melhorar (proposta, sem desenho): páginas voláteis.** O defeito de fundo é rastrear por proteção de
  página memória que o jogo reescreve a cada lista de comandos. A opção "devolver a página ao caminho rápido na coleta"
  segue rejeitada (10.65.1: contagem ≥ 1, quatro subsistemas). A alternativa não mexe em proteção por escrita: página
  limpa de buffer que foi escrita em N lotes seguidos é classificada volátil (por comportamento observado, regra
  geral, sem jogo), **deixa de ser protegida**, e a cada lote o cache a marca suja de uma vez; de tempos em tempos
  volta a ser rastreada um lote para confirmar que ainda é escrita. Some a espera **e** o caminho lento: a escrita do
  jogo fica no caminho rápido. O relaxamento é o mesmo das escritas seguradas (visível à GPU no lote seguinte).
- **Previsto (hipótese):** FE −2 a −5 ms, o teto do ETL de 10.53 (~164 ms/s), que o `EXP35` não entregou por causa do
  caminho lento; o custo novo é reenviar páginas voláteis não escritas naquele lote.
- **Antes do desenho (teto, 4.2):** metade da conta já está medida em 10.72 e 10.61, no FE: ~29 mil coletas de
  página/s para ~10,7 M acertos do memo, em ~1.090 lotes/s, ou seja ~27 páginas por lote com ~370 escritas cada (o
  fork cita ~38 por lote na praça). Falta saber se são **as mesmas** páginas de um lote para o outro: a linha
  `Write page census` (`a01f525f`, `medio`, só estatística) dá, por janela do relatório, as páginas distintas das
  chamadas de `OnCPUWrite` que chegam à trava. **Decide o número de páginas distintas contra o de chamadas**; a fração
  "em ≥ 90% dos lotes" é só indício (página escrita uma vez por quadro, e não por lote, também serve e fica fora dela).
  Poucas centenas a poucos milhares de páginas: segue para desenho (Neon; forks primeiro, `xLichx` `2dad3dbe` é
  vizinho). `calls past the table` alto (mais de 3.072 páginas por janela): espalhado, a proposta cai.
- **Derrubaria:** a contagem espalhada; ou o FE com o mod `60 FPS` (sem teto) e `collect-*` de volta não mostrar a
  cauda melhor em pares alternados, o que diria que o ganho de cauda de 10.72 era efeito do teto.
- **`collect-*` de volta para o grupo?** Possível como reversão de `0d96d981` (1.360 linhas, com harness e mutantes),
  mas não antes de fechar o alarme acima; fica atrás da contagem.

### 10.111 Leitura do censo de páginas: o conjunto é pequeno e fixo (planejador, 2026-11-29; partida `185103`, `26fd925a`, `medio`, relato do usuário por captura de tela)

Medido, uma partida (carregada pela pasta, logo depois da do Ocarina; FE por hipótese até o usuário confirmar), 11 janelas depois da carga, braço padrão
(`held_write_answer=mirror`):

| Janelas | `OnCPUWrite` na trava | Páginas distintas por janela | Lotes por janela | `calls past the table` |
| --- | --- | --- | --- | --- |
| carga (3) | 8,2 a 28,8 mil/s | 225 a 3.072 (teto numa) | 350 a 774 | 0, 0, 5 |
| cena (11) | 35,9 a 41,0 mil/s; as 8 últimas 38,9 a 41,0 | 1.819 a 2.615; as 6 últimas **1.886 a 1.895** | 958 a 1.301 | 0 |

Ocarina, partida `184935` (mesma build e perfil; o `.info` traz o nome do jogo), uma partida:

| Janelas | `OnCPUWrite` na trava | Páginas distintas por janela | Lotes por janela | `calls past the table` |
| --- | --- | --- | --- | --- |
| abertura (6) | 0,1 a 2,6 mil/s | 3 a 851 | 0 a 285 | 0 |
| cena (4) | 11,6 a 14,8 mil/s, depois 26,6 mil/s | **374 a 435** | 899 a 1.527 | 0 |
| uma janela de troca | 66,9 mil/s | 3.072 (teto) | 2.237 | 1.998 |
| cena seguinte (2) | 8,0 e 12,4 mil/s | 260 e 261 | 2.037 e 2.635 | 0 |

- **Ocarina: mesmo padrão, conjunto menor** (~400 páginas, ~30 a 35 passagens por página por segundo). O conjunto
  muda com a cena (435 → 260) e há uma janela de troca que estoura a tabela: a classificação tem de entrar e sair
  rápido e aguentar a rajada da troca sem custo. Isso responde à segunda medida pedida abaixo para o Ocarina.

- **O conjunto é fixo:** nas seis últimas janelas a contagem varia 9 páginas em ~1.890 (7,4 MiB). São as mesmas
  páginas voltando (hipótese forte: a contagem não diz quais, mas um conjunto que rodasse não pararia no mesmo número).
- **Cada página passa pela trava ~21 vezes por segundo** (40 mil ÷ 1.890): perto de uma vez por quadro, não por lote.
  Bate com `0 pages written in >=90%` dos lotes, que era só indício (10.110).
- **Veredito pelo critério de 10.110: segue para desenho.** Poucos milhares de páginas concentram todas as ~40 mil
  esperas de trava por segundo das threads do jogo.
- **O que o número muda na proposta:** a página é escrita uma vez por quadro e há ~250 a 300 lotes por segundo. Marcar
  as ~1.890 sujas a cada lote reenviaria, em todo lote, as que são usadas em vários lotes sem serem reescritas. O
  desenho tem de escolher o grão da marca (por lote, exato como as escritas seguradas; ou relaxado declarado, com o
  conteúdo conferido por amostra) e dizer o custo de reenvio de cada um.
- **Pedido de desenho (Neon, classe contrato; fundação 4.2 se depender de outra peça):** classificar por comportamento
  observado, sem jogo; entrada e saída da classe com contador e linha de log; página que a GPU escreve fica fora;
  texturas ficam fora (filtro de página); caminho antigo intacto atrás de política; forks primeiro (`xLichx`
  `2dad3dbe`). Grandeza direta: chamadas de `OnCPUWrite` na trava (40 mil/s → perto de 0) **sem** subir
  `slow writes/s` (o que derrubou o `EXP35`), e bytes reenviados por segundo. Previsto no quadro: −2 a −5 ms no FE
  (hipótese, teto do ETL de 10.53).
- **Derrubaria:** os bytes reenviados custarem mais que as esperas tiradas; ou o conjunto mudar de cena para cena a
  ponto de a classificação viver entrando e saindo (medir o censo numa segunda cena e no Ocarina).
- **Custo do censo ligado:** uma busca numa tabela de 4.096 entradas por página, dentro da trava, em toda chamada; só
  com `medio`. Sai junto com a decisão do desenho.

### 10.112 Rascunho de contrato das páginas voláteis de buffer (2026-11-29, sobre `852d424a`)

**Proposta.** `volatile_buffer_pages=off|on`, fundação E5 (`AGENTS.md` 4.2), padrão `off`. Páginas de buffer que a CPU
reescreve com frequência deixam de pedir proteção pelo cache de buffers. A Trás confere o conteúdo no primeiro uso de
cada lote e só envia os bytes alterados. A fundação habilita o A/B de remoção da espera em `OnCPUWrite` na praça do FE.
Com `off`, o custo previsto é um teste do modo nos pontos de integração, com censo, tabela e cópias da fundação inativos.

**O que sustenta.** `WritePageCensus::Note` conta incidências por página que chegam ao caminho com trava, inclusive páginas
de uma mesma chamada que cruza fronteira. O número de chamadas que realmente bloquearam vem do ETL. A variação pequena
de cardinalidade no FE sustenta a hipótese de recorrência, sem identificar as páginas. A janela de relatório é de pelo
menos 4 s (`back_thread_stats.cpp`, `Report`); o denominador é `OnCachedWrites` com dados. Sujar todas as ~1.890 páginas
em 250–300 lotes/s moveria **1,8–2,2 GiB/s** se todas fossem consumidas a cada lote (hipótese de teto de tráfego).
No Ocarina, ~400 páginas a 225–382 lotes/s dão **0,34–0,58 GiB/s**. Uma marca por quadro seria mais barata e deixaria
uma escrita entre listas atrasar até o próximo quadro. A checagem sob demanda preserva o grão de lote e cobra pelo
conjunto efetivamente consumido. Reusa `DeferredPageCaching`, o porte de `xLichx` `2dad3dbe` já presente em `6e9d1448`
(`perf-ledger.md` 6.3–6.4). Esse porte retira o custo de desproteger de dentro da trava. A classificação e a checagem são
o delta local. A leitura direta das pontas de `xLichx` e `xFritchx` ficou bloqueada nesta sessão (HTTP 403); a comparação
usa o levantamento registrado e o código do porte local.

**Elegibilidade e classificação.** A chave é a página física de 4 KiB e a geração de seu backing. Mudança no conjunto
de aliases invalida a geração usada na classificação.
Começar por páginas inteiras de buffers usados só para leitura pela GPU, com todos os usos passando pelas rotas de
sincronização auditadas. Textura (inclusive buffer de textura), código ou dados de shader lidos fora dessas rotas,
handles, listas, reports, destino de GPU/DMA e páginas com cópia, download ou escrita segurada pendente vetam aquele
backing. Um uso desconhecido veta também. Consultar os donos de página, inclusive aliases, antes de desproteger e antes
de registrar qualquer uso incompatível. O censo vira observação de candidatas elegíveis: entrada após 8 avisos de escrita
distribuídos por pelo menos 3 lotes distintos em 250 ms (limiares iniciais para a medida). Limitar observação a 3.072
páginas e a classe ativa a 2.048 (até 8 MiB de cópias de referência). Em tabela cheia, novas candidatas seguem protegidas
e somam ao contador. Revalidar em rodízio com proteção após 1 s, expirar após 250 ms sem consumo ou 8 lotes consumidos sem
mudança, e exigir nova observação na entrada seguinte. Nenhuma classificação usa título, endereço fixo, nem evento de cena.

**Estado e proteção.** O cache Vulkan guarda a classe, a versão consumida e o último conteúdo enviado por página e pela
identidade do buffer residente. Uma marca separada em `WordManager` suspende apenas a contribuição de proteção do cache
de buffers em `UpdatePagesCachedBatch`. A transição passa pelo rastreador que serializa mapa, geração e contagem de
referências da página. Desproteger depois de publicar o estado volátil. Na saída, manter a checagem ativa até restaurar
a proteção e invalidar as gerações e os memos de upload. O primeiro uso incompatível espera essa transição e roda a
sincronização antiga sobre o conteúdo atual, antes de usar ou entregar a página ao novo dono. `MarkWrittenBuffer`, cópia
de buffer, registro de página de lista, `TrackImage`, registro de dependência de shader e desmapeamento têm de revogar
antes de publicar o novo uso. A mesma barreira cobre uma desproteção já enfileirada, aliases, reuso de endereço e fim de
sessão. Em caso de dúvida sobre o backing, falha de transição ou caminho sem cobertura, ficar no rastreio normal e contar
o motivo. Sem esperar a Render segurando trava de cache ou de mapa.

**Visibilidade e upload.** A época do consumo avança nos limites de `GPU::Impl::InvalidateGPUCache` já ordenados com o
trabalho da Trás, inclusive chamada cujo `Gather` sai vazio. Fences e aplicação fora da Trás preservam a ordem de
publicação dessas fronteiras. A época do censo serve só para medir. No primeiro uso da página em cada época, antes de
qualquer atalho de buffer limpo, copiar pelo caminho de leitura de memória de convidado do upload para staging e comparar
essa cópia com os bytes enviados ao buffer residente. Usar comparação de bytes inteira e enviar da mesma cópia staging
quando diferente. Uma página fora do consumo do lote custa zero bytes de comparação ou upload. Recriar ou trocar o
buffer força a primeira sincronização. Cópia, geração e destinação ficam na mesma ordem que `SynchronizeBuffer` e os
comandos destacados pelo `EHalf` de `TryPostDraw`. A Render reproduz o comando do pacote sem reler RAM. Os memos de
geometria e UBO só podem responder após a checagem do lote para todo o intervalo usado. Os consumidores que não passam
por esse ponto perdem a elegibilidade. O relaxamento declarado é reutilizar o primeiro conteúdo observado no mesmo lote
mesmo se a CPU o reescrever entre dois usos. Escrita ordenada depois da primeira checagem fica visível no primeiro uso
do lote seguinte. A segurança da leitura de RAM segue o contrato do upload existente. A saída é `off`.

**Regra de coerência.** A página volátil nunca entra como escrita segurada de página limpa. `GPUDirtyMemoryManager`,
`HeldWriteMirror`, `CachedWriteMemory` e o alarme de D1 continuam atendendo o caminho normal. Antes de qualquer marca de
GPU, entrega de download ou reaproveitamento de backing, a página tem de estar protegida e fora da classe. Uma sobreposição
detectada com estado volátil é erro: desarma novas admissões, registra o endereço e retorna ao rastreio normal. Um único
caso reproduzível de imagem errada ou divergência fora da janela relaxada derruba o braço.

**Régua.** Primeiro validar cobertura no censo de páginas elegíveis, em `off`, inclusive segunda cena do FE e troca de
cena do Ocarina. Se as rotas cobertas não concentrarem a maior parte das incidências, parar antes de ampliar o contrato.
`[VolatileBufferPages]` dá o modo efetivo e, com `medio`, admissões, saídas por motivo, saturação, páginas ativas,
checagens por época, bytes comparados/reenviados por segundo e custo de staging, além de sobreposições. No mesmo `Release`,
comparar `off` e `on` alternados na praça do FE sem teto de 30 FPS e no Ocarina embaixo da sacada e após troca de cena.
Alvo inicial: queda de pelo menos 80% nas incidências do censo da cena estável (~40 mil/s → ≤8 mil/s), queda nas esperas
do ETL e `slow writes/s` dentro do ruído. Medir o efeito com a proteção realmente retirada (`cached count` chega a zero).
Separar bytes relidos da RAM dos bytes realmente copiados à GPU. A previsão de
−2 a −5 ms no FE ainda é hipótese de 10.110. Se comparação, upload ou churn devolverem a espera ao quadro, retirar a
fundação. Na validação do contrato, reaproveitar os casos dos harnesses de `gpu-written-lists` e `buffer-commands` para
cobrir revogação antes do primeiro uso incompatível, reuso de endereço, lote vazio, dois usos com escrita entre eles e
reprodução atrasada da Render. Os casos novos derrubam a remoção de cada guarda correspondente.

### 10.113 Pré-revisão do rascunho 10.112: a direção serve, três pontos impedem o código (planejador, 2026-11-29; a pedido do usuário)

**Serve ao propósito?** Na direção, sim: tira a proteção das páginas que o jogo reescreve, mantém o grão de lote das
escritas seguradas e troca "marcar tudo sujo" por conferir o conteúdo no primeiro uso, que era o risco de 10.111.
A régua pede o que derrubou o `EXP35` (`slow writes/s` no ruído). Como está, porém, não entrega o ganho medido:

- **[B1] Os limiares de entrada e saída contradizem o censo.** Entrada: 8 avisos em 250 ms. Medido em 10.111: cada
  página passa pela trava ~21 vezes/s no FE (5 em 250 ms) e ~33/s no Ocarina (8 em 250 ms, no limite). No FE quase
  nenhuma página entraria. Saída "8 lotes consumidos sem mudança": a página muda uma vez por quadro e há ~9 lotes com
  dados por quadro (mais os vazios, que o rascunho também conta como época); ela sairia quase todo quadro. Os limiares
  têm de ser na escala do quadro (por exemplo, escrita em N de M janelas de ~100 ms; saída por tempo sem mudança).
- **[B2] Falta o teto do custo novo, e ele cai na Trás.** O ganho previsto é das threads do jogo; a comparação de
  4 KiB e a cópia de referência rodam na Trás, que é o limite do FE em 70 a 82% do quadro. O custo depende de quantos
  pares (página, época) são consumidos por segundo, e isso ninguém mediu: de ~1.890 por quadro (barato, ~0,2 ms) a
  ~1.890 × dezenas de épocas (alguns ms, mais que o ganho). `AGENTS.md` 4.2 pede o teto antes do código: contar, só
  com estatística, os usos por página do censo por época de `InvalidateGPUCache`, inclusive as vazias. O critério de
  queda precisa de número do lado da Trás (por exemplo, `back` ocupada não sobe mais que o ruído).
- **[B3] É contrato demais antes de provar que tirar a espera move o quadro.** O `EXP35` tirou a espera inteira e o
  quadro do FE não andou; a hipótese de 10.110 (foi o caminho lento que comeu o ganho) ainda não foi medida. Antes de
  elegibilidade por aliases, revogação em seis donos e cópias de referência, cabe um experimento de teto barato
  (4.1, atrás de `getenv`): página do censo acima do limiar, nunca escrita pela GPU (`SessionGpuWrittenPages`), deixa
  de voltar a "limpa" no cache de buffers (fica sempre suja, sem proteção própria; texturas seguem protegendo as
  suas). Reenvia a cada uso, então mede o **lado do jogo** sem o caminho lento: se nem assim a cauda ou o quadro do
  FE melhorarem (com o mod `60 FPS`), a fundação cai sem custo; se melhorarem, o contrato de 10.112 se justifica e a
  conta de bytes reenviados sai do mesmo log.

Sugestões, não bloqueiam:
- **[D1] O grão como política** (`lote|quadro`): pela regra "na dúvida, o rápido" (4.1), o relaxado por quadro deve
  ser braço medido, não descartado no desenho.
- **[D2] Forks:** a leitura de `xLichx`/`xFritchx` ficou sem fazer (403 na sessão do autor); o planejador tem os
  clones e confere antes do fechamento.
- **[D3] Tamanho:** 2.048 páginas ativas cabem no FE medido (~1.890) com 8% de folga; uma cena maior satura. Dizer o
  que acontece na saturação além de contar.

**Estado:** `em desenho`; volta ao autor pelos três [B]. O revisor final lê depois do delta.

### 10.115 FE com o mod `60 FPS`: a sonda corta passagens e derruba o quadro (2026-11-29)

Uma partida por braço, `185103` (`26fd925a`, `medio`) e `192214` (`390e10cb`, `medio` + `EDEN_VOLATILE_PAGES=1`).
Os `.info` confirmam FE pelo ID `04007EF01F8AE000`, `Release`, PGO desligado e as mesmas políticas e opções registradas.
Ambos aplicaram o IPS `60 FPS` e usaram `Native present swap interval 1`. O diff em `src/` entre builds é só a sonda.
As primeiras três janelas de apresentação são parecidas (19,2, ~50, ~56/48 FPS). O trecho de jogo diverge depois.
Faltam confirmação da rota por captura de cena, repetição alternada no mesmo executável e os CSVs originais. Os logs
e os `.info` estão em `docs/logs/2026-11-29-volatile-390e10c/`.

| Grandeza | `off` | `on` |
| --- | ---: | ---: |
| `FrameStats` #8–11, quadros / tempo | 451 / 16,018 s | 125 / 16,370 s |
| Quadro médio / FPS nesse trecho | 35,5 ms / 28,2 | 131,0 ms / 7,6 |
| Quadros acima de 100 ms nesse trecho | 0/451 | 85/125 |
| `1% low` no trecho automático de cada `.info` | 4,5 FPS | 2,3 FPS |
| Censo de escritas e tomadas `OnCPUWrite`, por segundo | 40,7 mil / 71,8 mil | 9,6 mil / 15,2 mil |
| Espera total `OnCPUWrite` das threads do jogo | 777 ms/s | 474 ms/s |
| `slow writes/s`, todos os núcleos | 1,30 M | 0,31 M |
| Trás ocupada / `stage buffers` em E | 81,7% / 10,9% | 84,5% / 47,1% |
| Espera `Finish` na Trás | 15,6 ms/s | 135,3 ms/s |
| Download de tabela de handles, tempo médio por chamada (mediana das janelas) | 187 µs | 6.492 µs |

Stats de CPU são medianas de quatro relatórios entre 43 e 60 s de cada log. A janela `FrameStats` usa os mesmos números
de relatório de apresentação após a abertura. As taxas por segundo caem junto com a produção de quadros. Normalizando
aproximadamente, o censo passa de ~1.440 para ~1.260 incidências/quadro, e a espera somada do jogo passa de ~28 para
~62 ms/quadro. A diferença de `1% low` cobre o trecho automático de cada execução, com aberturas distintas.

**Leitura.** A sonda reprova como implementação: manter sujo a cada uso derruba o quadro e a cauda. A alta de `stage
buffers` e `Finish` aponta para pressão de sincronização e upload na Trás. Os milhões de incidências em `KeepMask`
registrados no 10.114 contam passagens repetidas. Continuam sem medida os bytes efetivamente reenviados, os pares
distintos (página, época) de [B2] e o ganho que seria possível sem o reenvio repetido. [B3] fica sem evidência para
promover o contrato. Manter a chave desligada. Uma eventual confirmação usa `390e10cb` nos dois braços na mesma cena.

### 10.116 FE com o mod `60 FPS`: limite de 16 ms recupera o quadro (2026-11-29)

Partida `195146`, log do usuário. O log confirma `131ed096`, FE pelo ID `04007EF01F8AE000`, stats `medio`, IPS `60 FPS`,
swap interval 1 e modo `EDEN_VOLATILE_PAGES=2`. Faltam `.info`, CSV, imagem e controle no mesmo executável. Comparação
com o 10.115, uma partida por braço. Quadro nas janelas `FrameStats` #8–11 e CPU pela mediana dos relatórios entre 43 e
60 s de cada log (quatro nos braços anteriores, cinco no modo 2).

| Grandeza | Controle histórico | Modo 1 | Modo 2 |
| --- | ---: | ---: | ---: |
| Quadro médio / FPS | 35,5 ms / 28,2 | 131,0 ms / 7,6 | 37,0 ms / 27,0 |
| Acima de 40 ms no trecho | 30/451 | 123/125 | 78/433 |
| Acima de 100 ms no trecho | 0/451 | 85/125 | 0/433 |
| `stage buffers` em E | 10,9% | 47,1% | 11,4% |
| Espera `Finish` na Trás | 15,6 ms/s | 135,3 ms/s | 16,2 ms/s |
| Censo de escritas / tomadas `OnCPUWrite` | 40,7 / 71,8 mil/s | 9,6 / 15,2 mil/s | 39,4 / 69,1 mil/s |
| Espera total `OnCPUWrite` | 777 ms/s | 474 ms/s | 809 ms/s |

O limite entrou em ação cerca de 95–99 mil vezes por janela nas quatro janelas `[VolatilePages]` de 45–58 s. As
transições adiadas caíram de milhões para cerca de 94–98 mil por janela. No modo 2, a segunda passagem dentro de 16 ms
faz o upload atual e segue a transição normal para limpa. A volta de `stage buffers` e `Finish` para perto do controle
sustenta a hipótese do reenvio repetido. A volta da espera de `OnCPUWrite` para perto do controle mostra que o limite
também devolve o custo de proteção das escritas. Sem ganho demonstrado frente ao controle histórico. Manter `off`.

### 10.117 Núcleo: false sharing no anel da trás e threads fora do `pin` (2026-11-29, sobre `14423f8b`)

Caça no núcleo (`cpu_manager`, `core_timing`, `gpu_thread`, `gpu_split`, colocação das threads), a pedido do usuário.

- **False sharing no `GpuSplit` (verificado no código; layout pelo `clang -fdump-record-layouts`, MSVC presumido
  igual).** Antes de `82076d9b`, a linha 0 do objeto tinha `system` e `ring`, que a trás relê a cada entrada (as
  chamadas indiretas do `Execute` impedem guardá-los em registrador), junto com `write_position`, que a frente escreve a
  cada `Commit`. A linha 1 tinha `consumed_cache`, `publish_check` e `front_engine`, que a frente lê a cada comando,
  junto com `upload_word_held`, que a trás grava a cada entrada (`std::exchange`). Microbenchmark na nuvem com o mesmo
  padrão (Xeon de 4 vCPUs, 3 rodadas por braço): 20–51 ns por entrada contra 5–12 ns com a trás numa linha própria.
  **Previsto:** 1–3 ms por quadro no Ocarina (2,28 M entradas/s, `findings.md`), na trás e na frente. **Derruba:** o
  MSVC manter `ring` e `system` em registrador (sobraria só a linha 1) ou nenhum ganho acima do ruído. `82076d9b` põe
  os campos da frente e os da trás em linhas próprias. Sem chave (não muda comportamento): A/B por build contra
  `14423f8b`.
- **O `pin` só afasta os núcleos do jogo (verificado).** Só frente, trás, render e núcleos do jogo chamam
  `PinCurrentThread`. `VulkanWorker` (`TIME_CRITICAL`, ~13 ms por quadro no overlay), `HostTiming`,
  `GPUFencingThread`, os workers de shader e as threads do driver podem dividir o núcleo físico das threads da GPU.
  Experimento `EDEN_GPU_CPU_SETS=1` (`321f511d`, desligado): CPU sets padrão do processo sem esses núcleos, e
  seleção explícita nas três threads da GPU. Hipótese: que o padrão do processo vale para threads que já existem
  (a `HostTiming` nasce antes).
- **Visto, sem código:** no Zen (`monitorx`), o `Event::WaitFor` (`common/thread.cpp:670`) espera em `MWAITX`. A
  `HostTiming` (`HIGHEST`) fica rodando para o sistema enquanto houver evento na fila, e um acordar espúrio devolve
  timeout antes da hora (`:688`). `timer_resolution_ns` é gravado e nunca lido. Hipótese, não conferida no STL do MSVC:
  `FrontWake::Sleep(500 µs)` dorme ≥ 1 ms, porque o `wait_for` arredonda para milissegundos.

### 10.118 Conferência de uma análise externa do núcleo, e retirada de 10.117 (2026-11-29, sobre `9a50197f`)

**Retirada (10.117):** o "previsto 1–3 ms" do false sharing não apareceu. Na partida do usuário, nada mudou no quadro
com `82076d9b` nem com `EDEN_GPU_CPU_SETS=1`. O layout fica (não custa nada); a chave sai em `cdd82709`.

Uma análise de outro agente, que leu 10 arquivos e o log `ultimo.txt` do usuário (os números dela não foram conferidos
aqui), foi checada contra o código:

| Alegação | Veredito | Evidência |
| --- | --- | --- |
| `GuestStreamer::pending_sync` guarda o id de um Payload publicado cedo; o WFI postado é recusado por `OtherStreamersHavePendingSync` | verificado, mas **não cortar** | `query_cache.h:66`, `:466`; `vk_rasterizer.cpp:4712`. O id "vazado" é o que leva o valor até a cópia da GPU no WFI seguinte (`SyncWrites`; o slot liberado guarda o valor, `query_stream.h:142`); levar essa sincronização dentro do pacote do WFI é contrato |
| Flags compartilhadas presas em E; `ShouldSyncView` sempre verdadeiro | verificado, e pior | com vertex input e blending dinâmicos (padrão na RTX), nada em E limpa `VertexInput`, `VertexBinding*` e `Blending` (`fixed_pipeline_state.cpp:190`, `:248`; só `UpdateVertexInput` da R, `vk_rasterizer.cpp:6207`). Cada pacote as leva de novo à R, que refaz vertex input e blending a cada draw. Experimento `EDEN_VIEW_SHARED_FLAGS=1` (`e782256f`) |
| `FrontTakeListDraw` cai sempre em `MacroOnBack` | verificado | `on_back` fixo em `On` desde o E1-B (`maxwell_3d.cpp:85`, `:1036`). Reabrir é contrato (posse dos registradores da macro) |
| Gather agrupado copia a cada draw (`vk_buffer_cache.cpp:1094`) | verdade, **conserto proposto errado** | `needs_gather` vem do `write_tick`, que só muda em escrita de storage pela GPU (`buffer_cache.h:3129`), não em upload da CPU; o caminho não agrupado tem o mesmo risco latente |
| `RETURNS_BOOL` sempre falso (`invoke_result` sem `_t`) | verificado, herdado; **não consertar como está** | ligar a saída antecipada muda o `FlushRegion`, que hoje faz semi-flush de todas as queries da faixa |
| `CopyBlock` anda pelo destino (`memory.cpp:378`) | verificado, herdado | corrigido em `2fa9ebe1`; só `Read`/`WriteIoMemoryImpl` usam |
| `IsGranularRange` usa `page_index` | verificado, herdado | sem chamador: código morto |
| `IsRegionRegistered` aborta no primeiro buffer | falso | os buffers são alinhados à página de cache (`AlignedCacheBufferRange`): o primeiro achado sempre cobre a faixa |
| Lock duplo no `TryPostDraw`; `played.notify_all()` a cada pacote | verdade, pequeno | uma trava a mais por draw postado; `notify_all` sem espera não entra no kernel. Não feito |

### 10.119 Segunda rodada da análise externa: o que entrou e o que caiu (2026-11-29, sobre `af338cdf`)

A análise de 10.118 voltou com uma lista em dois níveis e números de perfis do usuário (`a8e735fa22-play-fe.json`,
`ocarina.json`; não conferidos aqui). Conferido no código:

| Item | Feito / veredito | Evidência |
| --- | --- | --- |
| Segundo lock por draw postado no `TryPostDraw` | **feito** `c62222c9`, sem chave (mesmo efeito) | o lote de storage só cresce na metade de E, sob o mesmo lock (`BeginStorageBatch`, `vk_buffer_cache.h:311`); sem scatter, a limpeza não grava nada |
| `played.notify_all()` em todo `Retire`; atômicos de E e R numa linha | **feito** `94a99458` | par de Dekker `front_waiters`/`played` (`seq_cst` nos dois lados); 30 casos `[render-thread]` em O2, TSan e ASan; mutante "nunca notificar" trava um caso (morto por tempo esgotado) |
| `Read<T>` sem o `host_ptr` | **feito** `da11bf9a` | o mesmo ponteiro que `HandleRasterizerWrite` já recebia |
| `consumed` a cada 4.096 palavras atrasa o `WaitListCut` | **experimento** `EDEN_CONSUMED_EARLY=1` (`d9da1e0f`) | só no corte de lista; no dreno completo o alvo é o fim do anel, e a trás já publica quando seca |
| `binding_epoch` fora da chave do memo de UBO | **cai** | o memo também garante que o `buffer_id` guardado existe (`buffer_cache.h:1199`); `CreateBuffer`/`DeleteBuffer` sobem o epoch. A tradução já tem memo próprio (`TranslateBindGpuAddr`) |
| Não invalidar os keeps de UBO no compute | **já medido** | `EDEN_UBO_KEEP_COMPUTE` (`b01522b9`, saiu em `124190ac`: nenhum dispatch preservou keep) |
| 3 `fetch_add` por binding de storage nativo | **só com stats** | atrás de `Probes(Storage, Medium)` (`buffer_cache.h:4632`): custo da medida `medio`, não do jogo |
| Cópia do `NativeQmdScheduler` na frente | adiado | `CopyStatesFrom` já é incremental (`native_qmd.h:49`); a cópia inteira só ocorre fora da janela de 4.096 mudanças; é custo da frente, que espera a trás |
| `e2_samples_budget=e2-2` padrão; `RingCapacity` 64→128 | medir antes, sem código | `EDEN_POLICY=e2_samples_budget=e2-2` já existe; `RingCapacity` dimensiona também o array de `PostedSlot` (`vk_rasterizer.cpp:618`) |
| `WordManager`, `FenceManager`, `LandReadDownload` fora do lock, `WaitForRenderAtDrain` no corte, gather coerente, WFI com o `SyncValues`, `occl-lean`, upload inline, `FrontTakeListDraw` | adiados | mexem em coerência ou sincronização: pedem desenho antes do código |

### 10.120 Terceira rodada da análise externa: VIDS desligado por erro de versão e quatro bugs (2026-11-29, sobre `ecdbd9d8`)

**Correção de 10.118:** o log do usuário (`20261129-172449`, NVIDIA 610.88) mostra `Disabling broken
VK_EXT_vertex_input_dynamic_state` e `dyna_state: EDS2`. Sem VIDS e sem blending do EDS3, E já limpa `VertexInput` e
`Blending` (`fixed_pipeline_state.cpp:211`, `:250`); só `VertexBinding*` fica preso. Nessa máquina, a R não refaz
vertex input nem blending a cada draw, e `EDEN_VIEW_SHARED_FLAGS` só destrava o salto de sincronização da view. Com
`EDEN_NVIDIA_VIDS=1`, o `VertexInput` passa a ficar preso, e as duas chaves se medem juntas.

| Item | Veredito | Evidência / feito |
| --- | --- | --- |
| VIDS desligado na RTX | **bug de versão** | `vulkan_device.cpp:1311` compara o empacotamento da NVIDIA com `VK_MAKE_API_VERSION(580, 119, 2, 0)`, cujo major passa de 7 bits; 580.119, 610.88 e 999.99 falham todos. Experimento `EDEN_NVIDIA_VIDS=1` (`ab3802c3`). A checagem da Intel tem o mesmo problema de formato |
| `KeplerCompute::uploads` cresce em modo nativo | **verificado**, feito `857a66a6` | o `launch` (0xaf) é tomado por `ProcessNativeMethod` (retorna `true`), então o `clear` nunca roda |
| Volta do stream buffer zera cursores antes de checar | **verificado**, herdado, feito `5540345e` | a chamada seguinte toma o offset 0 em uso ou percorre faixa invertida |
| Padding das entradas de descritor no `memcmp` | **verificado**, feito `d1b1aa89` | imagem e endereço deixam 4 bytes, texel buffer 16; o reuso do último payload (`vk_graphics_pipeline.cpp:3057`) via diferença |
| Upload inline de várias palavras pula bytes pendentes | **verificado**, feito `9fca3e8f` | `engine_upload.cpp:122`: o caminho direto movia `flushed_offset` sem gravar o pendente |
| `AlphaToCoverageEnable` sobrescrito no `tables[0]` | verificado, herdado; não feito | só pesa com alpha-to-coverage dinâmico (EDS3); a palavra já tem três donos |
| Pontilhado de linha fora do `Size()`; `depth_bounds` mortos | verificado; não feito | raro, e mexer no layout invalida o cache de pipelines em disco |
| `DrawArrayInstanced` deixa `Instance` armado | código igual ao do yuzu; não feito | pede contador antes de mudar a semântica do draw |
| Corrida do `native_turing` na criação de pipeline | não acontece nessa máquina | só lido sem suporte a geometry shader |
| `notify_all` por chunk no `VulkanWorker` | verdade, pequeno | ~6.000/s numa thread fora do gargalo |
| Submit com a GPU ociosa a cada 100 µs | experimento `EDEN_IDLE_SUBMIT_US` (`7be0e91d`) | calibra latência contra submits |
| Retomadas do QMD por `data_upload`, trava do staging, `FrontTakeListDraw` | adiados | mexem na simulação da frente ou em sincronização |

`upload-staging-harness` já quebrava antes (`guard` não declarado no `FreeDeferred` extraído): não cobre esta entrega.

### 10.121 Consertos de bug viram padrão; o que espera desenho (2026-11-30, sobre `362d3c94`)

Usuário, 2026-11-30: "se é correção de bug não importam os ganhos"; tudo se mede junto. Viraram padrão, sem chave:
`014b1226` (versão da NVIDIA lida no formato dela: VIDS volta a 610.88), `8fa081dd` (flags compartilhadas limpas em E
após o pacote do draw postado), `afb8165d` (alpha-to-coverage com flag própria), `eaf78ce0` (pontilhado de linha no
hash da chave, `depth_bounds` mortos fora; cache de pipelines 39 → 40), `2957e1e7` (`RETURNS_BOOL` com
`invoke_result_t`; `FlushRegion` continua visitando todas), `f2f538ee` (`IsGranularRange`, sem chamador), `db6cd540` (a
frente respeita `EDEN_MME_JIT=0`) e `8dcbeb8d` (o fim de um laço de `DrawArrayInstanced` não redesenha
`regs.vertex_buffer`). Na primeira partida, o cache de pipelines (versão nova, e o VIDS muda a chave) é refeito. O
`pipeline_cache.py` já recusava versões acima de 43; a chave gráfica agora tem 1.048 bytes (6 × 8 + 1.000).

**Esperam desenho** (mexem em coerência, sincronização ou na simulação da frente; nenhum tem dono):

| # | Item | Alvo / evidência | Fonte |
| --- | --- | --- | --- |
| D1 | O WFI postado leva o `SyncValues` do `GuestStreamer` (`pending_sync` por valor) | WFIs recusados por "other sync" | 10.118 |
| D2 | `FrontTakeListDraw` sob `macro_on_back`: cair só quando a macro toca registrador em posse da trás | draws de lista caindo em corte | 10.118 |
| D3 | Gather coerente: um tick de dados também no upload da CPU, depois `needs_gather` no caminho agrupado (o não agrupado já confia nele) | cópias e barreiras por draw | 10.118, 10.119 |
| D4 | `LandReadDownload` copia fora do `buffer_cache.mutex` | espera nas travas dos caches | 10.119 |
| D5 | `FenceManager`: `ShouldFlush` e `CommitAsyncFlushes` numa aquisição; `PopAsyncFlushes` sem trava quando não há o que baixar | idem | 10.119 |
| D6 | `WordManager` sem heap nem `sort` sob a trava | idem | 10.119 |
| D7 | `WaitListCutSlow` sem `WaitForRenderAtDrain` quando a lista não precisa da R | espera da frente no corte | 10.119 |
| D8 | `occl-lean`: pular o estágio de fragmento quando nada dele é observável | 37–40% dos draws | 10.119 |
| D9 | Upload inline sem `AllQuiet` global (e a checagem de página única) | catch-ups por upload inline | 10.119 |
| D10 | Retomadas do QMD por `data_upload`: espelhar o upload pequeno na frente; tabela plana no `NativeQmdScheduler` | tempo da frente | 10.120 |
| D11 | `StagingBufferPool`: destruir buffers fora da trava, tick fotografado, stream próprio da R | disputa da trava do staging | 10.120 |
| D12 | Memo de UBO: revalidar o `buffer_id` pela faixa em vez do `binding_epoch` global | ~86% de falha do memo | 10.119 |
| D13 | `SendOwed` com a divisão parada (`LeaveFront`): o `LandListWord` não tem trás que o rode | lacuna de contrato, caminho raro | 10.120 |
| D14 | `VulkanWorker`: `condition_variable` simples e notify só com espera; upload sob demanda; barreira de XFB só com XFB | tempo do worker | 10.120 |
| D15 | Leituras lentas do núcleo do jogo: armadilhas seletivas sob `trap-early`; geração por página | `CPUCore_0` lendo páginas em cache | 10.119 |
| D16 | `RingCapacity` 64 → 128 (também dimensiona os `PostedSlot`), depois da medida do `e2-2` | anel cheio no FE | 10.119 |
| D17 | Checagem de VIDS da Intel: mesmo erro de formato, limiar no formato da Intel a definir | sem placa para conferir | 10.120 |

### 10.122 Conferência da RFC externa de desserialização (planejador, 2026-11-30; sobre `97a8962c`)

**De onde vem.** Quarta rodada da análise externa (10.118 a 10.120), agora como RFC (`vibeden_pipeline_redesign.md`, na
conversa; escrita sobre `9a50197f`, `ecdbd9d8` e `362d3c94`). Tese: no FE nenhuma thread satura (trás 22,3 de 37,4 ms,
render 12,1, frente 12,6, jogo 21,9; relato, uma captura), então o quadro é espera em cadeia, e o caminho é tirar
espera e passar trabalho da trás à render. Conferida no código de hoje por três subagentes (um por bloco) e por
amostra minha em cada bloco; os números da RFC não foram conferidos aqui.

**A base de medida da RFC tem quatro furos (verificado nos docs):**
- "`EDEN_IDLE_SUBMIT_US=300` piorou 36,2 → 37,4 ms": a partida tinha cinco chaves juntas (`e2-2`, `CONSUMED_EARLY`,
  `IDLE_SUBMIT_US`, `NVIDIA_VIDS`, `VIEW_SHARED_FLAGS`), uma partida por braço, ruído do FE 0,7 a 0,9 ms (10.52). Não
  se atribui a uma chave.
- O alvo de 18,2 ms é o Fritchii v6.5 no **Ocarina** (tabela 1.1 da RFC); não há medida da referência no FE com o mod.
- "Bolha = quadro − trás" é a conta de `performance-roadmap.md` 4, item 4: fecha por coincidência.
- As esperas de kernel citadas (frente 431 ms/s na trás, trás 214, 44 pelos núcleos) são as de 9.5 (`a8e735fa`,
  2026-11-26): antes do mod `60 FPS` e de tudo o que entrou desde então. O grafo de espera de hoje não foi medido.

**A direção confere com o que já se mediu aqui:** ficou o que tirou espera entre threads (`trap-early`,
`inline_upload_runs`, `EXACT_QUERY_FLUSH`); o que moveu trabalho empatou (E2-1, E2-3; 10.108). A ordem e a leitura do
log de hoje, que pesa a favor de também tirar trabalho da trás, estão em 10.123.

**Item a item** (veredito: verificado em `97a8962c`, salvo onde dito):

| RFC | Veredito no código | Já medido ou feito | Destino |
| --- | --- | --- | --- |
| 3, B1 a B9 | B1, B2, B4, B5, B8, B9 já entraram; B3 em outra forma (padding zerado, não compactado); B7 não ocorre nesta máquina; B6 sem caso dado | 10.120, 10.121 | nada; B6 pede o caso |
| 4.1 `OnCPUWrite` sem trava | causa confere (`PlanHeldWrite`, `RasterizerVulkan::OnCPUWrite`). **Protocolo inseguro como escrito:** sob a trava, `BufferCache::OnCPUWrite` também derruba keeps de UBO (`NoteUniformWrite`), retira proveniência de palavra de lista, subtrai de `early_landed` e mexe em palavras `u64` comuns do `WordManager`; há janela de escrita perdida (a trás consome o bit e reprotege entre o `fetch_or` do núcleo e a desproteção); `GPU_MOD` não sai de `SessionGpuWrittenPages` (`CopyBuffer` marca o destino inteiro só no tracker) | `EXP35` zerou a espera e o quadro do FE empatou, cauda melhor (10.110); "devolver ao fastmem" rejeitado (10.65.1); EXP35-B1 (10.85) | **F3** (10.123) |
| 4.2 lock do `TryPostDraw`, pré-teste no `CaptureHandles` | o lock já saiu (`c62222c9`); o pré-teste é `EDEN_CAPTURE_FAST=1` | grupo de 10.108 | grupo do testador |
| 4.3 `Finish` fora das travas | cadeia confere (`CaptureHandles` → `LendDraw` → `PrepareDraw` → `DownloadBufferMemory` com as duas travas); `SubmitForHostRead`, `WaitForHostRead` e a fila `read_downloads` existem. Risco: coletada, a faixa deixa de ser GPU-modified; escrita do jogo na janela é aplicada direto e o pouso a cobre com bytes velhos | `EDEN_SPECULATIVE_HANDLES=1` (`afa2b149`) tira a mesma espera | **F2** (10.123); M5 |
| 4.4 A (pousar antes do orçamento) | confere; o descarte é limite (bytes seguem GPU-modified e armados), `read_early_dropped` não separa fila de bytes | — | **X2** |
| 4.4 B e C | guardas deliberados: escrita tomada por `Gather` fica em `thread_local` de outra thread, sem endereço a filtrar; pouso parcial marcaria `early_landed` errado | D1 (10.47, 10.67) | cai |
| 4.5 `WordManager`, `FenceManager` | leitura confere; `Read<T>` já feito (`da11bf9a`); pular as travas do `PopAsyncFlushes` pede sinal sem trava que não existe | D5, D6 | `parado` até um perfil dar ≥ 1 ms |
| 4.6 armadilhas de leitura | não conferido nesta rodada | D15 | fica em D15 |
| 4.7 páginas sempre sujas | é a sonda das páginas voláteis | 131 ms com ela; empate com o limite de 16 ms (10.115, 10.116) | cai como está; valem os [B] de 10.113 |
| 5.1 corte sem a render | confere: `WaitListCutSlow` espera com `front_waiting_drain` e termina em `WaitForRenderAtDrain`; os bits de página são postos pela trás. `NoteQueuedRelease` sobe até a posição da liberação, não até `write_position`; todo bit de sync sobe (`NoteListCut`). `cut_ticks` para antes da espera da render: esse tempo não tem contador. `min(pos, last_gpu_producer_pos)`: o rastreador não existe | teto 0,0 ms no FE com `gpu_written_lists=off` (9.4), no teto de 30 FPS; D7 | **F2**, na forma da referência (10.123) |
| 5.2 QMD na frente | fluxo confere (`PlaceUpload` descarta os bytes → `Waited` → `Behind` → dreno). "Copia e refaz o mapa a cada retomada": **falso**, `CopyStatesFrom` é incremental (janela de 4.096) | D10 | no FE não pesa (6 ms/s de drenos por acquire); no Ocarina são 166 a 205 ms/s: entra em **F2** (10.123) |
| 5.3 cadência da trás | constantes conferem (256, 8, `AfterIdle` 8, giro 8.192); a releitura de `published` já existe no topo do laço; sem chave | — | sem prioridade (10.123) |
| 5.4 `FrontTakeListDraw` | cai sempre em `MacroOnBack` (`on_back` fixo); a forma `owner.Any()` é de risco baixo, a por registrador não (não há conjunto de leitura da macro) | D2 | **X4** |
| 5.5 `lazy_cut` | **infundado:** os bits só existem depois que a trás roda o produtor, e o corte é o que garante isso antes de classificar | — | cai; o teto é M1 |
| 6.1 `e2-2` padrão, anel 128 | `e2-2` segue `off`; "validado" não: quadro no ruído em 10.52. `alignas` e `notify` condicional já feitos (`94a99458`). Anel: `PostedSlot` leva cópia de registradores | D16 | M3; o anel cai no FE (`slot wait` 0,1 ms/s, 10.123) |
| 6.2 upload inline | já passa sem alcançar com as páginas quietas (`AllQuiet`); os pacotes novos não existem; `caught up` conta upload fora do caminho quieto, não espera (`xp3_inline_caught_up`) | D9 | **F1** (10.123) |
| 6.2 fence, cópia, DMA | todos alcançam a render antes; fence tem efeito visível ao jogo (semáforo, syncpoint) | o Fritchii posta esses (`ONEF_LEAN`, `findings.md`) | **F1** (10.123) |
| 6.2 `QueryHeldWriteMirror` | `CatchUpRender` volta na hora para thread que não é trás nem frente | — | cai: sem efeito |
| 6.2 `FlushCommandsBatched` | **inseguro como escrito:** o `if` lê `draw_counter`, que a render escreve enquanto toca (`MaybeSubmitAfterPlay`) | — | cai |
| 6.3 UBO copiado na render | **premissa cai:** o guarda de escrita (`render_pages.h`) só cobre página de imagem, shader, pool e query. A escrita seguinte da trás no mesmo cbuf chegaria antes da leitura da render; marcar a página faria toda escrita alcançar a render | a referência deixa a metade de buffers na trás (`draw-path-plan.md` 32.171); E2-3 empatou | cai como escrito; o trabalho entra em **F1** com fonte imutável |
| 6.4 dispatch na render | as peças só existem para draw; o scheduler grava de uma thread só | teto 0,3 a 0,5 ms estimado, não medido (10.65.3); a referência posta (`OP_DISPATCH=7`) | **F1** (10.123) |
| 6.5 `FillStages` | varre 5 × 32, não 6 × 18; pular a cópia de `draw_state` deixa a vista da render velha | E2-1 sem ganho (10.39, 10.52) | cai |
| 6.6 submit ocioso | o padrão já é 100 µs; `record_serial` não é atômico | — | M2 |
| 6.6 `NATIVE_FLUSH_DRAWS` | já é `EDEN_FLUSH_DRAWS`; `RenderPeriodicFlush` foi apagado com ganho zero (10.108) | — | M4 |
| 6.6 `DispatchWork` com o gate recusado | é a janela em que a trás prepara: `UNREACHABLE` de duas threads no scheduler | — | cai |
| 6.7 `occl-lean` | — | medido e apagado (10.73) | cai; D8 só reabre com dado novo |
| 6.7 WFI por valor, gather | não conferidos de novo | D1, D3 | ficam |
| 7.1 bindless | não conferido | — | **F4** (10.123) |
| 7.2 clang e PGO | — | Clang sem ganho; PGO fora da régua (`plan.md` 4) | cai |

### 10.123 Plano final de desserialização: quatro fundações (planejador, 2026-11-30; sobre `c0f3be67`)

**Decisão do usuário (2026-11-30):** este plano passa à frente dos outros itens de `plan.md` 1; **nenhum código
começa antes do "vai" dele**. Substitui a ordem de 10.122 (no registro). Entram as considerações do autor da RFC
sobre 10.122, levadas pelo usuário.

**O que as considerações mudam.**
- **Acatado:** o eixo são mudanças de forma, não ajustes. Cada frente entra como **fundação** (`AGENTS.md` 4.2):
  julga-se pela grandeza direta, e o quadro cobra as fundações **juntas**, no ponto de parada. É a resposta ao
  argumento do gargalo irmão: o `EXP35` zerou a espera do `OnCPUWrite` com a trás a 70% e o quadro não andou
  (10.110); isso condena aquele mecanismo (escritas lentas ×10), não a frente.
- **Acatado:** os experimentos X não ganham ciclo próprio; vão de carona no primeiro build, ou caem.
- **Corrigido pela medida de hoje (abaixo):** a "bolha de 15,1 ms" é do HUD com cinco chaves. No controle padrão a
  trás trabalha 26 de 35 ms: a distância até ~20 ms no FE é mais **trabalho na trás** do que espera. Isso pesa a
  favor da frente 1 delas (tirar trabalho da trás) mais do que a própria RFC supõe, e contra pacotes para upload
  inline, cuja espera é pequena nos dois jogos. QMD na frente só pesa no Ocarina.

**Onde está o quadro (medido nos logs que já temos; usuário, 2026-11-30: o plano tem de se sustentar neles).** Por
partida, a mediana das janelas de 4 s da cena; na tabela, a faixa entre partidas. FE na praça: quatro partidas em dois
builds (`171022`, `171357`, `171848` em `fb02184a`, sem o mod; `185103` em `26fd925a`, com o mod `60 FPS`). Ocarina
embaixo da sacada: três partidas padrão em `fb02184a` (`163935`, `164338`, `171238`) e uma com `EXACT_QUERY_FLUSH` +
`PAYLOAD_QUERY_NO_CATCHUP` (`164943`, as duas chaves que vão à promoção). Todas `medio`, `Release`. Guardadas:
`docs/logs/2026-11-29-desserializacao-fb02184/` (uma por braço) e `2026-11-29-volatile-390e10c/`.

| Grandeza | FE (4 partidas) | Ocarina padrão (3) | Ocarina, duas chaves (1) |
| --- | --- | --- | --- |
| Quadro | 35,2 a 35,6 ms | 34,7 a 35,6 | 31,4 |
| Trás: trabalho (+giro); ocupada | 25,4 a 26,2 (+1,6 a 1,8); 81 a 83% | 26,0 a 27,7 (+4,5 a 4,9); 91% | 24,5 (+2,4); 88% |
| Render: trabalho (+giro) | 10,5 a 10,9 (+12,8 a 13,3) | 9,6 a 10,4 (+16,3 a 17,2) | 11,1 (+11,3) |
| Frente; núcleo mais ocupado do jogo | 13,7 a 14,8; 23,5 a 24,5 | 14,3 a 14,7; 31,4 a 33,5 | 14,2; 27,4 |
| Trás dormindo com o anel seco; frente esperando o jogo (ms/s) | 157 a 171; 170 a 184 | 54 a 59; 0 | 84; 1 |
| Frente esperando a trás (ms/s) | corte 404 a 428; acquire 6 | corte 124 a 126; acquire 166 a 180 (~360/s com release de QMD de compute); lista escrita pela GPU ~250 | 134; 202; 137 |
| Trás dormindo pela render (ms/s); alcances/s | 22,4 a 22,8; 1.290 a 1.540 (`blit or copy` ~330, `lend draw` ~280, `query` ~140, `memory invalidate` ~95, `signal fence` ~53) | 7,5 a 14,6; 22 a 23 mil (`memory flush` ~20 mil, `query` ~1.150, `wait for idle` ~790) | 14,1; 3.780 (`memory flush` 1.440, `query` 1.040, `wait for idle` 900) |
| Travas dos caches nos núcleos do jogo (ms/s) | `OnCPUWrite` 748 a 800; `other` 6 a 9 | `OnCPUWrite` 80 a 84; `other` 231 a 235 | 107; 282 |
| Escritas lentas; leituras lentas (por s) | 1,28 a 1,29 M; 8 mil | 0,75 a 0,77 M; 3,4 M | 0,86 M; 1,65 M |
| Leituras do jogo que esperam a GPU (ms/s) | 43 a 50 | 140 a 152 | ~250 |
| Spans do draw em E (% da parede): `stage buffers`; `buffers`; `post entry`; `capture handles`; `lock wait` | 10,6 a 10,9; 7,6 a 8,0; 4,2 a 4,3; 2,4 a 2,6; 2,8 a 3,5 | 9,9 a 10,0; 5,4 a 5,8; 5,1 a 5,3; 4,2 a 4,5; 1,1 | 11,0; 5,9; 3,5; 4,9; 1,3 |
| Compute; upload inline em E (% da parede) | 5,8 a 6,0 (5.791 dispatches/s, 0 postados); 0,8 | 5,5 a 5,6; 3,1 a 3,3 | 6,2; 3,5 |
| Draws rodados em E por orçamento de amostras; emprestados (por s) | 298 a 342; 324 a 368 | 962 a 1.028; 427 a 453 | 1.391; 625 |
| `Finish` na trás (ms/s) | 15,5 a 15,9 | 0 | 0 |

- **Os números não dependem do dia nem do build:** no FE, quatro partidas em dois builds dão o mesmo quadro (35,2 a
  35,6 ms) e as mesmas esperas, **com e sem o mod**. O teto de 30 FPS nunca segurou a praça, então valem sem ressalva
  as medidas de antes dele: tirar o corte de lista não muda o quadro do FE (`gpu_written_lists=off`, 0,0 ms, 9.4), e o
  `e2-2` derruba os emprestados com o quadro no ruído (10.52). **Retirada:** "o FE mede pouco por estar encostado no
  teto" (10.108) e a ressalva igual de 10.110.
- **Nos dois jogos a trás é o muro** (82% e 91% ocupada) e a render tem folga; `stage buffers` + `buffers` são 15 a
  19% da parede nos dois. Conta do FE (soma minha): 35 ≈ 26 de trabalho da trás + 1,6 de giro + ~2,5 parada (trava
  1,2, render 0,8, `Finish` 0,5) + ~6 com o anel seco. As esperas da trás somam 4 a 5 ms; o resto é trabalho.
- **Teto do Ocarina sem draws nem dispatches** (`125028`, `f617a0c`, `diag_skip=draws-dispatches` com `e2-2` e três
  chaves; uma partida; `diag_skip` zera as queries e corta draws, é teto e não previsão): 20,1 ms, com a trás em 12,2
  (62% ocupada), a **frente em 16,7 e o núcleo do jogo em 19,0**. Sem mexer no lado do jogo e na frente, o Ocarina não
  passa de ~20 ms. O núcleo do jogo do Ocarina pode ser em parte laço de espera (hipótese H6 de 9.3: as leituras
  lentas por quadro caem de ~119 mil para ~52 mil e ~6 mil nos três braços); julga-se F3 pelas leituras lentas e
  pelas travas, não pelo tempo do núcleo.
- **Contadores:** `front_guest_wait` é a thread `GPU` esperando a fila (`gpu_thread.cpp`); os demais foram lidos pelo
  nome da linha. `Wait(tick) on other threads` não entra na conta do jogo (`performance-roadmap.md` 4, item 4).

**O que a referência faz (verificado em `xFritchx` `main`, `15345d1`, v6.5; `xLichx` não lido):**
- As esperas da frente em lista, QMD, leitura de macro e dispatch terminam quando **a trás rodou o alvo e a render
  tocou o report mais novo de antes dele** (`GpuSplit::Reached`, `OneFollower::GuestWriteOpMark`; `ONEF_WAITS_E`,
  ligado pelo preset `ONEF_LEAN`). Acquire, fence e mapa seguem esperando a render.
- A busca de uma entrada de lista espera só o **trabalho de compute e de cópia** enviado antes do último sync
  (`WaitForSyncedWriters`, `NoteWriter`), e entrada que começa entre métodos, sem cópia na fila, não espera
  (`EDEN_NX2_LIST_WAIT_SKIP=1`, embutido); as que não esperaram são conferidas na trás, no lugar delas.
- O preset embutido (`main.cpp`) posta fence, DMA e dispatch (`POST_FENCE`, `OP_DMA`, `OP_DISPATCH=7`), deixa
  invalidação e cópia inline em E (`INVAL_E`, `COPY_E`) e queries sem estacionar E (`QUERY_OPS`).

**As fundações** (numeradas como as frentes das considerações):

| # | Forma | Grandeza direta (hoje, FE) | O que habilita | Referência | O que a derruba |
| --- | --- | --- | --- | --- | --- |
| **F1** | **Trás e render num fluxo só.** (a) fence, cópia, DMA, dispatch, invalidação e query deixam de alcançar a render; (b) a metade de buffers do draw sai da trás ou encolhe: cópia de UBO na render só com **fonte imutável** (bytes do anel ou do pacote, não a memória do jogo; 6.3 da RFC caiu), ou memo que acerte (D12: 85% de falha); (c) dispatch dividido | trabalho da trás 26 ms; `stage buffers` + `buffers` 6,4 ms; compute 2,0 ms; alcances ~1.550/s e 22 ms/s dormindo | a trás deixa de ser o muro: é o que faz F2 e F3 aparecerem no quadro | (a) e (c): preset da v6.5; (b): lá fica na trás (`draw-path-plan.md` 32.171) | trabalho da trás não cair ≥ 2 ms no FE; `E waited for R holding a cache lock` > 0; imagem |
| **F2** | **Frente e GPU sem fila.** (a) espera de lista na forma da referência (posição da trás + marca do report; só escritores; entrada entre métodos não espera); (b) tabela de handles sem `Finish` sob as travas do draw (4.3); (c) acquire respondido sem dreno quando a release é de QMD de compute (5.2 da RFC) | FE: corte 404 a 428 ms/s; `Finish` ~15,7 ms/s e 28 draws emprestados/s por tabela. Ocarina: a frente espera a trás ~500 a 565 ms/s (acquire 166 a 205, corte 124 a 136, lista escrita pela GPU 137 a 250) | a frente não vira o muro quando F1 encurtar a trás (no teto do Ocarina ela já está em 16,7 de 20,1 ms) | (a): v6.5, acima; (b): não lido | esperas de corte não caírem ≥ 70%; lista escrita pela GPU lida velha (Ocarina, Bananza) |
| **F3** | **Núcleos do jogo fora da trava e do caminho lento.** Escrita: `OnCPUWrite` sem a trava do cache de buffers (4.1 redesenhado por inteiro, ou trava por região). Leitura: armadilhas seletivas e geração por página (4.6 da RFC, D15) | FE: `OnCPUWrite` 748 a 800 ms/s, `lock wait` de E 1,2 ms, 1,28 M escritas lentas/s em 1.895 páginas (10.111). Ocarina: 3,4 M leituras lentas/s, `other` 231 a 282 ms/s, leituras esperando a GPU 140 a 250 ms/s | o lado do jogo deixa de ser a segunda cadeia cheia; no Ocarina é o piso de ~20 ms | `xLichx` `2dad3dbe` vizinho (10.110); Fortune's Eden (10.109) | espera e leituras lentas não caírem ≥ 80% **sem** as escritas lentas subirem nem a trás ocupar mais |
| **F4** | **Tabelas de handles sem a CPU** (indexação de descritores) | em E: `capture handles` 0,8 ms (FE) e 1,5 a 1,7 ms (Ocarina), e os 85 downloads/s do FE; na render: `handles`, `resolve`, `push images` e descritores, 13 a 16% da parede (uma janela de cada jogo), numa thread com folga | — | não lido | teto em E abaixo de 1 ms depois de F1 |

**Ordem dos desenhos** (um desenho e um delta por fundação; revisão minha): **F1 e F3 primeiro**, que são as duas
cadeias cheias; **F2** em seguida (a parte (a) é quase porte, e no FE só aparece com a trás mais curta); **F4 por
último**, depois do ponto de parada, com o teto e uma pergunta respondidos antes: quem cria a view de um handle que
a CPU deixou de ler (hipótese: sem isso a tabela continua tendo de ser lida).

**Ponto de parada.** Com F1 e F3 atrás de política e medidas juntas no FE com o mod: quadro ≥ 4 ms menor ou cauda
melhor (`>40 ms/min`, `1% low`), Ocarina dentro do orçamento. Não deu: replaneja-se antes de F2(b) e F4.

**Medidas: os logs já respondem o que decide a ordem; o que falta só confirma e não segura desenho nem código.**
- **Respondidas:** M1 (corte de lista no FE: 0,0 ms, 9.4, e a frente esperando uma trás ocupada explica) e M3 (`e2-2`:
  emprestados caem, quadro no ruído, 10.52).
- **Confirmações, quando houver rodada:** M5 `EDEN_SPECULATIVE_HANDLES=1` (escolhe entre o especulativo e o exato em
  F2(b)); M6 `render_thread=off` contra `on`; M7 ETL com admin (o que o núcleo do jogo espera, e se o do Ocarina é laço
  de espera). M2 e M4 (cadência de submit) por último.

**Carona no primeiro build (experimentos de `AGENTS.md` 4.1; nada antes do "vai"):** **X2** (pousar as cópias
prontas antes do orçamento: 134 descartes/s pelo limite; alvo, as leituras de ~50 ms/s) e **X4** (`FrontTakeListDraw`
com `owner.Any()`, Ocarina). X1 (giro da trás) e X5 (anel de 128; `slot wait` 0,1 ms/s, `full` 0/s) saem da fila; X3
virou F2(a).

**O que cada desenho tem de trazer (é o que a revisão confere; falta de um item é [B]):**
1. Base no commit de hoje, por arquivo e símbolo.
2. Grandeza direta, faixa prevista e o que derruba, com a linha da tabela acima.
3. **Tabela de estado:** cada campo que o caminho de hoje lê ou escreve sob a trava ou a espera que sai, quem mais o
   toca, em que thread, e o que o protege depois.
4. **A intercalação ruim escrita passo a passo**, com a ordem de memória de cada lado, e por que não acontece.
5. O que a referência faz (`xFritchx` `main`, `xLichx` `nx2`: arquivo e símbolo) e por que se segue ou não.
6. Política: desligado é o caminho antigo intacto; modo no log; contador de quando age; exato selecionável.
7. Teste que falha sem a mudança; onde há par de barreiras, litmus de duas threads com bytes reais.
8. O que difere do que já caiu: `EXP35`, páginas voláteis, E2-1, E2-3, `flush_clean_on_e`, `occl-lean`.

Por fundação, além disso:
- **F1:** por sítio de alcance, o efeito visível ao jogo e a ordem dele (fence: semáforo e syncpoint); de onde a
  render lê os bytes de UBO e por que eles não mudam até ela ler; o que acontece aos keeps de UBO; quem grava no
  scheduler (hoje uma thread só) e a ordem do dispatch entre os draws; o custo do pacote (E2-1 e E2-3 empataram).
- **F2:** a marca do report mais novo e quem a publica; o rastreador de escritores (não existe aqui) e o que conta
  como escritor; a conferência na trás das entradas que não esperaram; em (b), a escrita do jogo entre a coleta e o
  pouso, e a forma sem soltar trava no meio do `PrepareDraw` (baixar pelo caminho de leitura, `DownloadMemoryForRead`,
  antes das travas do draw; hipótese do planejador).
- **F3:** o que substitui cada efeito de `BufferCache::OnCPUWrite` além de marcar a página (keeps de UBO,
  proveniência de lista, `early_landed`, palavras do `WordManager`); a janela de escrita perdida; a objeção de
  10.65.1; de onde sai o bit de escrita da GPU (`CopyBuffer` só marca o tracker); o custo do lado da trás
  (10.113 B2); por que este e não as páginas voláteis.
- **F4:** a pergunta da view; o que muda na chave de pipeline e no cache de shaders em disco.

**Derrubaria o plano:** M6 com `render_thread=off` igual ou melhor (F1 vira cortar a render, não equilibrá-la); M7
mostrando o núcleo do jogo parado em outra coisa que não a trava (F3 desce na ordem); o ponto de parada sem ganho.
Não derruba: a idade dos logs. A tabela repete em dois builds e dois dias; um desenho que só fecha com um log novo
está apoiado em ruído.

### 10.124 Leitura do ETL e dos perfis de CPU de `8584985f` (planejador, 2026-11-30; capturas do usuário com admin)

Padrão (`play`), FE na praça e Ocarina embaixo da sacada, uma captura de cada: ledger do ETL (2,19 e 1,67 s) e perfil
de CPU com PDB (10,6 e 10,8 s). A captura deixa o jogo mais lento: valem as proporções. Os dois `.etl` foram relidos aqui por
núcleo do jogo (quem acorda cada um) e por CPU lógica (quem roda onde). Guardado:
`docs/logs/2026-11-30-etl-8584985/`. Tudo abaixo é medido, uma captura; o que é hipótese está dito.

| Thread | FE (ms/s) | Ocarina (ms/s) |
| --- | --- | --- |
| `GPUBack` | 620 na CPU; 376 dormindo: **202 pelo anel seco** (acordada pela frente, que esperava o `CPUCore_3` 162 e o `CPUCore_0` 39; 27,8 vezes/s, 7,3 ms cada), 70 pela render, **95 por núcleos do jogo** (237 esperas/s de 0,25 a 0,56 ms) | 883 na CPU (88%); 114 dormindo (51 pela frente) |
| `GPU` (frente) | 328 na CPU; 447 esperando a trás; 223 esperando o jogo | 504 na CPU; 469 esperando a trás, que nesse tempo estava na CPU em 428 |
| `GPURender` | 537 na CPU (giro dentro); 397 esperando a trás | 752 na CPU (giro dentro); 238 esperando a trás |
| `CPUCore_0` | 600 na CPU; **395 dormindo** em 3.364 esperas/s de 0,12 ms | **875 na CPU**; 118 dormindo em 2.941 esperas, todas abaixo de 2 ms, acordado por outros núcleos do jogo e `bsdsocket` |

Perfil da trás (% da CPU da thread):

| Função | FE (684 ms/s) | Ocarina (887 ms/s) |
| --- | --- | --- |
| `Channel<64>::Park` (giro esperando a render) | 12,7% (87 ms/s): `LendDraw` 6,5, `AccelerateSurfaceCopy` 2,8 | 15,0% (133 ms/s): **11,6 em macro → `ReadMacroMemory` → `FlushRegion` → `CatchUpRender`** (o ramo todo, 16,5%: 146 ms/s) |
| `TryPostDraw` | 44% (com `DrawDeferred`): `ConfigureImpl` 24,8, `Fill` 4,2, `CaptureHandles` 3,2 | 36,9%: `ConfigureImpl` 19,9, `CaptureHandles` 4,3, `Fill` 3,5, orçamento de amostras 3,0 |
| Compute (`KeplerCompute::CallMethod`) | 10,9% (`DispatchCompute` 7,4) | 10,2% (`DispatchCompute` 5,9) |
| Próprio, fora disso | `BackLoopImpl` 5,3; `ProcessDirtyRegisters` 5,0; `DrainQuietUniformWrites` 4,5; `Execute` 3,6 | `BackLoopImpl` 6,3; `SamplesStreamer::Pressure` 5,2; `ProcessDirtyRegisters` 3,1 |

Perfil do `CPUCore_0`: no FE (630 ms/s), 81,8% é código do jogo e 8,4% o caminho de escrita lenta (`Write32`/`Write64`
→ `HandleRasterizerWrite` → `OnCPUWrite`: `VirtualProtect` 2,2, a trava 1,8 na CPU, o corpo 1,1). No Ocarina (888 ms/s),
70,4% é código do jogo, ~6% leitura de relógio (`GetGuestCNTPCT`, `GetCNTPCT`) e ~6% leitura lenta
(`HandleRasterizerDownload`, `Read32`, `IsCommittedPage`, `SelectiveReadTraps`). No FE, o `CPUCore_3` gasta ~5% em
`MergeHeld` e `ForEachHeld` de `LandReadDownload` (o pouso de leitura roda na thread do jogo).

**O que isso decide:**
1. **Ocarina: 146 ms/s da trás (≈5 ms por quadro) estão no caminho que as duas chaves de query tiram.** Bate com os
   −3,0 a −3,6 ms de 10.108. É a maior fatia de F1(a), e já está escrita e medida: falta só promover.
2. **FE: metade do giro em `Park` é `LendDraw`**, e 300 a 340 dos empréstimos/s são orçamento de amostras (10.123),
   que o `e2-2` corta (10.52). Também já está escrito.
3. **FE: confirma as duas cadeias.** O anel seca uma vez por quadro, ~7 ms, esperando o `CPUCore_3` enviar; o
   `CPUCore_0` dorme 40% do tempo: 274 ms/s acordado por outros núcleos do jogo (espera do próprio jogo), 66 pela trás
   (45 em 3 esperas longas por segundo) e 48 pela render.
4. **Novo, FE: os núcleos do jogo dormem mais pela render do que pela trás.** Somados os cinco: **230 ms/s acordados
   pela `GPURender`** (4.586 esperas/s de ~50 µs, ~46 ms/s em cada núcleo) contra 144 pela `GPUBack`. A trava que a
   render segura é a do cache de texturas, que `RasterizerVulkan::OnCPUWrite` toma em toda escrita que o cache de
   buffers não segura, mesmo em página só de buffer (verificado no código). No sentido contrário, a trás dorme 95 ms/s
   por trava que um núcleo do jogo segura por 0,25 a 0,56 ms (o `CPUCore_3` em 41 dos 95); quem segura tanto, o ETL
   não diz.
5. **Ocarina: o `CPUCore_0` não dorme em trava nem em GPU.** Lá F3 é custo de CPU (relógio e leitura lenta, ~12% do
   núcleo), não espera; se os outros 70% são trabalho ou laço de espera do jogo, a captura não diz.
6. **Nos dois: `ConfigureImpl` (a metade de buffers do draw) é 20 a 25% da trás.** É F1(b), o maior bloco de trabalho.
7. **Nos dois, fora do pipeline:** a `HostTiming` fica 98% na CPU e roda em qualquer CPU lógica, inclusive nas duas do
   núcleo físico da frente (FE: 26% da CPU 3; Ocarina: 15 e 16% das CPUs 2 e 3) e nas da render; o `VulkanWorker`
   também não tem lugar; e os núcleos do jogo migram por dez CPUs lógicas (o `CPUCore_0` do Ocarina, 87% ocupado,
   passa 10 a 16% em cada uma de seis). A trás fica sozinha no núcleo dela.

### 10.125 Desenho da leva 1 de F1, em pacotes para codadores supervisionados (rascunho do planejador, 2026-11-30; sobre `e39332b4`)

**Por que esta leva.** Pela 10.124, duas peças **já escritas e medidas** cobrem a maior parte dos alcances de F1(a):
no Ocarina, 103 dos 133 ms/s de `Park`; no FE, ~33 dos 87. São promoções, sem contrato novo, e por isso cabem a
codadores baratos. O contrato novo (F1(b), F3, F2(a)) não está aqui: o desenho de cada um é do planejador e vem depois.

**Papéis.** O **supervisor** (agente intermediário) despacha um pacote por codador, confere pela lista abaixo e junta
no `dev`. O **codador** (o agente mais barato) implementa um pacote. Nenhum dos dois decide escopo, nome, padrão ou
contrato: está tudo neste texto. O que este texto não responde volta ao planejador; não se resolve por conta própria.

**Roteiro do supervisor, igual para todo pacote:**
1. `git fetch origin dev`; branch `coder/<pacote>` criado de `origin/dev`.
2. Pedido ao codador, só isto: "Leia `AGENTS.md`, `docs/roles/coder.md` e `critical-path-study.md` 10.125, pacote
   `<id>`. Faça só o pacote, nos commits listados. Relate no modelo de `handoff-template.md` 4.2."
3. Na volta, o supervisor roda ele mesmo (o relato não vale como prova):
   - `git diff --stat origin/dev...HEAD`: só os arquivos do pacote;
   - os comandos de "Verificação" do pacote, lendo a contagem de casos (zero casos não conta);
   - os mutantes do pacote, por nome: todos mortos por `CHECK`/`REQUIRE`;
   - `sh tools/msvc-check/run.sh origin/dev`: 0 achados;
   - `python3 -I tools/stats-sites/stats_sites.py --check`, `tools/docs-check/docs_check.py --check` e
     `--commits origin/dev..HEAD`, `tools/code-index/code_index.py --check`: sem `PROBLEM`;
   - o diff contra a lista "Não muda" do pacote.
4. Tudo certo: `--ff-only` no `dev`, uma linha no `validation-log.md` e a linha do pacote em `windows-pending.md`.
5. **Para e devolve ao planejador** quando: o codador precisa de arquivo fora da lista; um teste não mata o mutante
   dele; o `msvc-check` acusa algo que não se resolve nos arquivos do pacote; há dúvida sobre o que o texto quer; o
   mesmo pacote falha duas vezes com o codador mais barato e uma com o seguinte (`AGENTS.md` 2).
6. **Ordem:** P1 → P2 → P3 em série (tocam os mesmos arquivos). X2 e X4 podem correr junto com P1. No fim, um build
   do usuário com tudo.

#### P1. As duas chaves de query viram política, com padrão ligado

Classe contrato (sincronização entre a trás e a render); este é o desenho curto da promoção de `plan.md` item 0.

- **Move:** alcances `memory flush` do Ocarina, de ~20 mil para ~1.400/s; quadro −3,0 a −3,6 ms; FE igual (medido,
  10.108). **Derruba:** um `VERIFY MISMATCH`; a sombra do Ocarina piscando ao girar a câmera; três pares sem ganho.
- **Comportamento novo: nenhum.** `on` é o que `EDEN_EXACT_QUERY_FLUSH=1` faz hoje; `verify`, o que `=verify` faz.
- **Políticas** (`policy_registry.h`, no molde de `macro_query_reads`): `exact_query_flush` = `off` | `on` |
  `verify`; `payload_query_on_engine` = `off` | `on`, inativa com `exact_query_flush=off` e dito isso no log. As duas
  `EDEN_*` saem: o `getenv`, a linha de log de experimento e a linha de `env-switches.md`.
- **Três peças puras saem de `vk_rasterizer.cpp` para `render_view.h`** (nenhum harness compila o `vk_rasterizer.cpp`):
  1. `PostedQueryWords`: o que hoje são `posted_query_packet`, `MarkPostedQueryWord`, `ClearPostedQueryWord` e
     `HasPendingPostedQuery` de `PostedDraws`, com os mesmos tamanhos e a mesma regra de faixa larga.
  2. `DecideExactFlush(entradas)`: as checagens de `ExactFlushIsClean` na mesma ordem (pré-condições de thread e de
     halt; texturas; queries; buffers). Devolve `CatchUp`, `Clean` ou `AskBuffer`; com `AskBuffer` quem chama faz a
     consulta sob `buffer_cache.mutex`, como hoje. Devolve também o motivo, para os contadores de `verify`.
  3. `DecidePayloadOnEngine(entradas)`: as condições de `TryPayloadQueryOnEngine`.
- **Contadores** (hoje `on` não conta quando age): `exact flush clean` e `payload reports on E`, por segundo, na linha
  `Render thread`; os de `verify` ficam. A linha nova entra em `tools/stats-sites/enabled-sites.tsv`.
- **Testes** (`src/tests/video_core/render_view.cpp`): em `DecideExactFlush`, cada entrada sozinha vira `CatchUp` e
  `AskBuffer` só sai quando os bits de página não garantem limpo; em `PostedQueryWords`, pendente até `played`
  alcançar o número, limpar tira, colisão responde pendente, faixa de 64 palavras ou mais responde pendente, tamanho 0
  não; em `DecidePayloadOnEngine`, cada condição. Em `src/tests/common/policy.cpp`, os casos das duas políticas no
  molde de `macro_query_reads` (padrão, seleção, sem alias, texto encadeado dos padrões).
- **Mutantes** (`tools/frame-stats-harness/render-view-mutants.py`, um por checagem): a decisão ignorando imagem,
  alvo de render, marcação incerta, query postada, query ativa e thread; `AskBuffer` trocado por `Clean`; `>` trocado
  por `>=` na comparação com `played`; faixa larga respondendo "não"; payload ignorando fence e ignorando pendência.
- **Não muda:** a ordem das checagens; `MarkPostedQueryWord` depois de `CarryOp`; a limpeza das palavras só depois de
  todo `RunCarried` do lote; o `StampWrite` do payload; `SetTrackActiveQueries` uma vez, antes de qualquer report;
  `macro_query_reads`.
- **Arquivos:** `src/core/policy_registry.h`; `src/video_core/render_view.h`; `renderer_vulkan/vk_rasterizer.h` e
  `.cpp`; `back_thread_stats.h` e `.cpp`; os dois arquivos de teste; o script de mutantes; `enabled-sites.tsv`;
  `docs/env-switches.md`.
- **Commits, um efeito cada:** (1) as três peças puras com testes e mutantes, comportamento igual e as `EDEN_*` ainda
  valendo; (2) as políticas no lugar das `EDEN_*`, padrão `off`; (3) os contadores; (4) padrão `on` nas duas.
- **Verificação:** `sh tools/frame-stats-harness/run.sh`; `python3 tools/frame-stats-harness/render-view-mutants.py`
  com os nomes novos; `sh tools/policy-harness/run.sh` e os mutantes de política que cobrem as duas.
- **Windows (A/B devido antes do `main`):** Ocarina e FE, três pares `exact_query_flush=off` contra o padrão; uma
  partida `verify` de cada jogo com 0 `VERIFY MISMATCH`; imagem do Ocarina girando a câmera.

#### P2. `e2_samples_budget=e2-2` vira o padrão

Classe: mudança de padrão. O código existe e tem testes e mutantes (10.45); nunca passou pelo revisor.

- **Move:** `lend draw` do FE, de ~280 para ~70/s (10.52), que é metade do giro em `Park`; no Ocarina, emprestados
  de 560 para 4/s e os 960 a 1.390 draws/s rodados em E por orçamento. O quadro ficou no ruído em 10.52: entra como
  fundação, julgada pelos emprestados e pelo `Park`. **Derruba:** um dos três contadores de 10.52 que têm de dar 0
  (`other`, `zpass bit against R's register`, `samples drains in a posted packet`); emprestados sem cair; imagem.
- **O que fazer:** o índice do padrão de `e2_samples_budget` em `policy_registry.h`; o comentário e a classe dos
  modos, que deixam de dizer "experimento"; o texto encadeado dos padrões em `policy.cpp`; `env-switches.md`.
  Nenhuma outra linha de código.
- **Verificação:** `sh tools/frame-stats-harness/run.sh`; `python3 tools/frame-stats-harness/e2-samples-budget-mutants.py`
  inteiro (muda padrão, `AGENTS.md` 6); `sh tools/policy-harness/run.sh`.
- **Windows:** três pares `off` contra o padrão nos dois jogos, com os três contadores; imagem (objetos que somem
  atrás de outros).

#### P3. Quem segura as travas dos caches fora da trás

Contador de medida (`AGENTS.md` 4.1): `getenv`, desligado, sem política, sem teste, apagado depois de responder.

- **Pergunta:** item 4 de 10.124. A resposta decide a forma de F3.
- **`EDEN_LOCK_HOLD_CENSUS=1`:** em cada entrada de `RasterizerVulkan` que toma `buffer_cache.mutex` ou
  `texture_cache.mutex` e pode rodar numa thread que não é a trás nem a render (`OnCPUWrite`, `OnCachedWrites`,
  `OnCacheInvalidation`, `InvalidateRegion`, `FlushRegion`, `FlushRegionForRead`, `GetFlushArea`, `UnmapMemory`,
  `ModifyGPUMemory`, `ReleaseFences`), por sítio: tomadas, tempo segurando (soma e máximo) e quantas passaram de 100 µs,
  numa linha `[LockHoldCensus]` por relatório de estatísticas. Só conta quando quem toma não é a trás nem a render.
- **Interferência (5.9):** ligado, dois carimbos de relógio por tomada; desligado, a leitura de um `bool` por sítio.
- **Arquivos:** `renderer_vulkan/vk_rasterizer.cpp` (e `.h` se precisar do membro); `back_thread_stats.cpp` só se a
  linha sair por lá. **Verificação:** `msvc-check`. **Windows:** uma partida `medio` do FE com a chave.

#### Carona (experimentos de 4.1, uma chave cada, desligados)

- **X2, `EDEN_EARLY_LAND_FIRST=1`:** em `BufferCache::RecordEarlyDownloads`, pousar as cópias prontas
  (`LandDoneReadDownloads`) antes do teste do orçamento, e contar à parte o descarte por fila cheia e por bytes. Alvo:
  `dropped by the bound` (FE 134/s) e a espera das leituras do jogo (FE ~50 ms/s). Cai com menos de 1 ms.
- **X4, `EDEN_LIST_DRAW_FRONT=1`:** em `Maxwell3D::FrontTakeListDraw`, cair em `MacroOnBack` só com `fs.owner.Any()`.
  Alvo, no Ocarina: `macro_on_back` da linha `Indirect lists` e as esperas `gpu-written list` (137 a 250 ms/s).
  Imagem: a geometria das listas escritas pela GPU. Cai com imagem errada ou sem queda.

**Fora desta leva, por ordem (desenho do planejador, um por vez):** F3 no lado da escrita, depois da resposta de P3;
F1(b), a metade de buffers do draw; o blit postado do FE e o dispatch; F2(a).

**Estado:** `entregue`; código no `dev` pelo "vai" do usuário (2026-11-30) antes do parecer, que agora cobre desenho e
diff juntos (relato em 10.127). Nada vai ao `main` antes do parecer e do A/B do Windows.

### 10.126 Desenho geral da desserialização: três estruturas, muitos consumidores (rascunho do planejador, 2026-11-30; sobre `38a1e443`)

**Pedido do usuário (2026-11-30):** sem visão de túnel, levar tudo em conta, generalizar. Esta seção passa a ser a
moldura; as frentes F1 a F4 de 10.123 e os pacotes de 10.125 cabem nela como consumidores. O que segue é desenho; os
números são os medidos em 10.123 e 10.124.

**O quadro inteiro, por classe de custo e não por sítio:**

| Classe | O que é | FE | Ocarina |
| --- | --- | --- | --- |
| **A. Espera por não saber** | uma thread espera ou trava porque não sabe se a outra ainda tem algo no que ela vai tocar | | |
| A1 | trás espera a render (giro em `Park` + sono) | 87 + 22 ms/s | 133 + 14 ms/s |
| A2 | frente espera a trás (corte, acquire, lista) | ~410 a 450 ms/s | ~470 a 565 ms/s, com a trás ocupada |
| A3 | núcleos do jogo param em trava de cache | pela render ~230, pela trás ~144 ms/s | `OnCPUWrite` 80 a 107, `other` 231 a 282 ms/s |
| A4 | trás dorme por trava que um núcleo segura | 95 ms/s | ~19 ms/s |
| A5 | jogo espera a GPU para ler de volta | 43 a 50 ms/s | 140 a 250 ms/s |
| **B. Trabalho na thread cheia** | a trás faz o que a render (10 a 17 ms de giro por quadro) poderia fazer, ou o que não precisava | | |
| B1 | metade de buffers do draw (`ConfigureImpl`) | 24,8% da trás | 19,9% |
| B2 | entrega do draw (`Fill`, `CaptureHandles`, orçamento de amostras) | 7,4% | 16,0% |
| B3 | compute | 10,9% | 10,2% |
| B4 | executar as palavras (`BackLoopImpl`, `Execute`, `ProcessDirtyRegisters`) | 13,9% | 11,9% |
| **C. Jogo e hospedeiro** | fora do pipeline da GPU | | |
| C1 | CPU do núcleo mais ocupado do jogo | 21,6 ms por quadro no ETL, 23,5 a 24,5 nas estatísticas (82% código do jogo, 8,4% escrita lenta): teto de ~41 a 46 FPS | 87,5% na CPU (70% código do jogo, ~12% relógio e leitura lenta) |
| C2 | colocação das threads | `HostTiming` 98% numa CPU, também no núcleo da frente; núcleos do jogo migrando | igual |

**Três estruturas resolvem as classes A e B.** Cada uma já existe em pedaços feitos sítio a sítio; o desenho é uma
forma só para cada, e todo sítio vira consumidor dela atrás de política.

**G1. Donos por página** (classes A3, A4, A5 e a leitura lenta de C1). Para cada página de 4 KiB, um bit por dono:
cache de texturas, shaders, buffer rastreado limpo, buffer escrito pela GPU, query, lista. Cada bit segue o
protocolo que `QuietPages` já tem e já testa: o dono limpa o bit **antes** de ler a memória do jogo; quem escreve
grava, faz a barreira e **depois** testa; quem liga confere a época. Quem consulta escolhe os donos que lhe importam e
só toma a trava do dono cujo bit está limpo. Hoje há cinco registros parciais disso: `QuietPages` (todos os donos num
bit só), `HeldWriteMirror` (buffer escrito pela GPU, lista), `SessionGpuWrittenPages`, os bits de página do
`IsRegionGpuModified` e `VolatilePages`. **Forma:** uma instância da classe `QuietPages` por dono, atrás de um índice
de donos; nenhuma classe nova, e os testes e mutantes da classe valem para todas. Consumidores:

| Consumidor de G1 | Donos consultados | Tamanho |
| --- | --- | --- |
| escrita do jogo, metade de texturas | textura, shader | FE 230 ms/s |
| escrita do jogo, metade de buffers | buffer limpo, buffer da GPU, lista (e os keeps de UBO) | FE ~144 + os 95 da trás |
| leitura do jogo e `GetFlushArea` | buffer da GPU, textura da GPU, query | Ocarina 231 a 282 ms/s e 3,4 M leituras lentas/s |
| invalidação (o `QuietPages` de hoje) | todos | já feito |
| `CaptureHandles` | buffer da GPU | 61 mil consultas/s, 80% já por bit |
| classificação de lista na frente | lista | já feito (`gpu_written_lists`) |

**G2. Posição pendente por página** (classes A1 e A2). Para cada página, o número do último pacote postado, ou a
última posição do anel, que ainda a lê ou escreve. Quem precisa da página espera **até aquele número** e não espera se
ele já passou. Hoje: `posted_query_packet` (só reports; é o P1), `RenderPages::Marks` (bits grudentos de "tem ou já
teve": depois do primeiro uso, toda escrita na página alcança a render para sempre) e, na frente, o corte que espera
tudo. Na referência é `Reached`, `GuestWriteOpMark` e `last_writer_position` (10.123). Consumidores:

| Consumidor de G2 | Hoje | Tamanho |
| --- | --- | --- |
| leitura de memória de macro (`FlushRegion`) | alcança a render inteira | Ocarina 146 ms/s: **P1** |
| escrita de stream, upload inline, blit e cópia, invalidação, query, `WaitForIdle` | alcança a render inteira, ou não, pelos bits grudentos | FE ~40 ms/s de `Park`, Ocarina ~30 |
| corte, acquire e lista na frente | espera a trás inteira (e a render) | FE ~410, Ocarina ~500 ms/s; só aparece com a trás mais curta |

**G3. Pacote imutável** (classe B e os empréstimos). Tudo o que a render precisa de um draw, dispatch, blit ou fence
vai no pacote, por valor ou por referência a bytes que não mudam mais; a trás nunca empresta, a render nunca lê
estado da trás. O draw já é assim, menos a metade de buffers; dispatch, blit, fence e o draw sem orçamento de
amostras ainda rodam na trás. Consumidores: o draw sem orçamento (**P2**, `e2-2`); dispatch, blit e fence (a
referência posta os três); a metade de buffers (cópia de UBO com fonte imutável, B1).

**Classe C não se resolve com essas três.** C1 é teto: no FE, G1 tira do núcleo 0 a escrita lenta e as esperas (4 a
5 ms por quadro); o resto é código do jogo. C2 é item próprio e barato de medir (experimento de `AGENTS.md` 4.1):
`HostTiming` e `VulkanWorker` fora dos núcleos da frente e da render, e o núcleo mais ocupado do jogo sem migrar. A
tentativa de 10.117 não mostrou ganho; a hipótese de que ela não pegou a `HostTiming` (criada antes) segue sem medida.

**Um modelo só de pacote de consumidor.** É o que o supervisor e os codadores repetem (roteiro de 10.125):
1. A decisão pura num header já testado: entradas → pular, esperar até N, ou caminho antigo; tabela-verdade e um
   mutante por entrada.
2. Política com o nome do consumidor: `locked` (o caminho de hoje, intacto) | `map` | `verify`. `verify` roda o
   caminho antigo e compara com o que o mapa responderia; `disagree` é contado, logado e tem de dar 0.
3. Contadores por segundo: pulou, foi ao caminho antigo, `disagree`.
4. A fiação no sítio.
5. Windows: uma partida `verify` por jogo, depois pares `locked` contra `map`, lendo a grandeza direta do consumidor.
6. O padrão `map`, em commit próprio.

O P1 de 10.125 já tem essa forma (é o primeiro consumidor de G2); o P2 é o primeiro de G3.

**Ordem dos consumidores, pelo tamanho somado nos dois jogos:**

| # | Consumidor | Estrutura | Estado do desenho |
| --- | --- | --- | --- |
| 1 | leitura de memória de macro | G2 | pronto: P1 (10.125) |
| 2 | draw sem orçamento de amostras | G3 | pronto: P2 (10.125) |
| 3 | escrita do jogo, metade de texturas | G1 | pronto: T1 a T3, abaixo |
| 4 | leitura do jogo e `GetFlushArea` | G1 | na fila de desenho (10.129) |
| 5 | escrita do jogo, metade de buffers | G1 | na fila de desenho; mapa de estado em 10.128 |
| 6 | os outros alcances da trás | G2 | sinal agrupado, `wait for idle` e report com fence prontos: F1, W1 e Q1 (10.129); o resto na fila |
| 7 | dispatch, blit e fence postados | G3 | blit e DMA de buffer prontos: B1 e B2 (10.129); o resto na fila |
| 8 | metade de buffers do draw | G3 | não é espera entre threads: fica depois da desserialização (10.128) |
| 9 | esperas da frente | G2 | pronto: N1 e N2 (10.129); N3 na fila |
| — | colocação das threads (C2) | — | experimento, em paralelo |

#### G1, consumidor 3: a metade de texturas da escrita do jogo

- **Hoje (verificado):** `RasterizerVulkan::OnCPUWrite` roda antes do store. Se o cache de buffers não segura a
  escrita, toma `texture_cache.mutex`, chama `texture_cache.WriteMemory` e depois `pipeline_cache.InvalidateRegion`.
  A render segura essa trava enquanto toca os draws.
- **Depois:** dois donos de G1, textura e shader. **Armam** (limpam o bit antes de ler a memória) os mesmos sítios
  que já armam o `QuietPages` geral: `TextureCache::ArmQuietPages`, os dois `Arm` do registro de imagem e o registro
  de entrada do `ShaderCache`. **Lê** a escrita do jogo, **depois do store**: `OnCPUWrite` só anota a faixa num
  `thread_local`, e o gancho que já existe em todo sítio de escrita (`CompleteRasterizerWrite`, de LW-B1) testa os
  dois bits e `HasPendingRemovals`. Quieto: nada. Não quieto: o caminho de hoje, com a trava. **Liga** esse mesmo
  caminho, quando a classificação sob a trava não acha imagem (`WriteMemoryWouldMark`) nem shader (`AnyEntryOnPages`),
  com `SetBatch` na época lida antes de classificar. É o molde de `RasterizerVulkan::InnerInvalidation`.
- **Por que é correto:** com o bit ligado vale a prova do topo de `quiet_pages.h` (quem viu o bit depois do store
  vem antes do `Arm`, e o cache lê a memória depois do `Arm`: lê o byte novo). Com o bit limpo, avisar depois do
  store é a ordem que as invalidações já usam. A ordem de hoje (avisar antes do store) deixa uma janela em que o
  cache relê entre o aviso e o store; a nova a fecha na metade de texturas.
- **Intercalações:** (a) núcleo grava, testa ligado; render arma e lê: lê o byte novo. (b) Núcleo testa limpo: toma
  a trava e marca, como hoje. (c) Quem liga contra quem arma: o `SetBatch` liga e depois confere a época, o `Arm` sobe
  a época e depois limpa (contrato existente). (d) Faixa anotada sem store (exclusiva que falha): o gancho roda igual,
  e um aviso a mais é inofensivo. (e) Mais faixas do que cabem no `thread_local` (apelidos): a que sobra faz na hora
  o caminho de hoje, contada.
- **Não muda:** a metade de buffers, antes do store, sob `buffer_cache.mutex`, e o retorno dela; a escrita segurada
  (pelo retorno ou pelo espelho) continua sem aviso de texturas; `locked` é o código de hoje na ordem de hoje.
- **Política:** `cpu_write_texture_notice` = `locked` | `map` | `verify`, padrão `locked`.
- **Grandeza direta:** `Cache locks: OnCPUWrite` (FE ~780 ms/s) e, no ETL, os núcleos acordados pela render (230 ms/s).
  **Previsto (hipótese):** a espera cai 40 a 60%; FE −1 a −2 ms por quadro pelo lado do jogo. **Derruba:** `disagree`
  acima de 0; textura velha em jogo; espera sem cair 30%.
- **Pacotes** (no modelo acima): **T1**, o índice de donos com as duas instâncias e a ajuda que arma o dono e o mapa
  geral juntos, sem leitor (comportamento igual; `quiet_pages.h`, `texture_cache.h` com CRLF, `shader_cache.cpp`, a
  criação no `vk_rasterizer.cpp`; testes e mutantes: a ajuda arma os dois mapas, e armar por outro dono não toca
  estes). **T2**, a política, a faixa anotada, o leitor no gancho, quem liga, os contadores e o `verify`
  (`policy_registry.h`, `core/memory.cpp`, `gpu.h` e `.cpp`, `rasterizer_interface.h`, `vk_rasterizer.h` e `.cpp`,
  `draw_shortcuts.h` para a decisão pura). **T3**, o padrão `map`, depois da medida.
- **Lacunas declaradas:** a referência não foi lida para este ponto; o OpenGL e o rasterizador nulo ficam em
  `locked`; nada disto foi compilado.

**Estado:** `em desenho`; rascunho com o revisor, junto de 10.125. Os consumidores 4 a 9 são desenhos a fazer, do
planejador, um por vez, cada um no modelo acima. Código só depois do parecer e do "vai" do usuário.

### 10.127 Relato: leva 1 de F1 no `dev` (supervisor, 2026-11-30; `ae332b43..` o commit deste relato)

**Pedido do usuário (2026-11-30):** o planejador auxiliar supervisiona 10.125 com subagentes, até acabar ou travar.
O código entrou antes do parecer do revisor; o parecer pedido em `inbox/reviewer.md` 1 passa a cobrir também o diff.

| Pacote | Commits no `dev` | Conferido pelo supervisor | Falta |
| --- | --- | --- | --- |
| X4 | `f6dfbe1a` | `msvc-check` 0; com a chave desligada as duas guardas novas são mortas (`list_draw_front` só nasce depois do ramo `on_back`, que é sempre `On`) (verificado, `maxwell_3d.cpp` `FrontTakeListDraw`) | Windows |
| X2 | `f3f5015d` | `msvc-check` 0, `stats_sites` 0; o pouso antecipado roda sob `buffer_cache.mutex` nos dois chamadores (verificado, `vk_rasterizer.cpp` `DispatchCompute` e fim de quadro) | Windows; o pouso só alivia a fila, não os bytes do quadro (`frame_bytes` zera em `NewFrame`) (hipótese do codador) |
| P1 | `ff06a20c..fe8471cb`, `bd9aedf7`, `68430aed` | ordem de `DecideExactFlush` igual à do `ExactFlushIsClean` antigo (verificado, `render_view.h`); `msvc-check` 0; 9 mutantes de política guardados e mortos | parecer; A/B e `verify` no Windows |
| P2 | `ebd03704`, `fb12b43e` | `msvc-check` 0; três mutantes do `mutants.py` reapontados e mortos (`e2sb-default-zpass`, `e2sb-full-note-missing`, `retired-e2-draw-path-named`, este quebrado desde antes do P1) | parecer do diff do E2-2; A/B no Windows |
| P3 | `9e781207` | `msvc-check` 0; os 19 `Hold` vêm depois da trava e do `CacheLockMark` (verificado) | partida do FE com a chave |

- **Desvios do texto:** P1 lê as entradas de E por um *probe* consultado só depois da checagem de thread (as marcas
  são só de E); com as duas políticas em `off`, `TryPayloadQueryOnEngine` lê quatro campos antes de sair (custo só em
  `off`). X4 pôs duas guardas a mais em `FrontRunMacro`, só ativas com a chave (o carry não vai inteiro à trás com
  marcadores). P3: `ReleaseFences` e a metade de buffers de `ModifyGPUMemory` não tomam trava no rasterizador.
- **Não rodou:** nenhum dos arquivos do Vulkan, `back_thread_stats.cpp` nem os templates do `buffer_cache.h` compilam na
  nuvem; o build do usuário é a primeira compilação de todos. O supervisor não rodou de novo os harnesses longos
  (contagens dos codadores em `validation-log.md`).
- **Resíduo achado:** o mutante `rdl-land-ignores-clean` acha três ocorrências em `read_downloads.h` (já no `origin/dev`
  antes da leva); fica no `handoff-planner.md` (o `backlog.md` está no teto).

### 10.128 Disposição dos consumidores 4 a 9 e o que vai aos codadores (planejador, 2026-11-30; sobre `95b026a6`)

Três levantamentos de código (subagentes, só leitura, um para cada um dos consumidores 5, 7 e 8, com amostra minha), a
releitura dos dois `.etl` por núcleo e a comparação com a referência. **As disposições "adiado" desta seção caíram em
10.129** (usuário: desserializar independente do ganho); o que se achou continua valendo. Na leitura de então, **nenhum
dos seis ganhava pacote de contrato:** três são pequenos, um vai além da referência sem fonte segura, e dois dependem de uma medida que ainda não
rodou. O que segue diz o porquê de cada um, o que os codadores fazem já e a ordem dos desenhos que faltam.

| # | Consumidor | O que se achou | Disposição |
| --- | --- | --- | --- |
| 4 | leitura do jogo | No Ocarina os seis núcleos dormem só ~50 ms/s pela trás e ~36 pela render (medido, ETL); o `other` de 231 a 282 ms/s é quase todo giro. Sobra ~6% de CPU do núcleo 0 em leitura lenta: 3,4 M/s em página rastreada, ~12/s delas escritas pela GPU. Causa (verificado, `memory.cpp`): com o flush reativo ligado toda página rastreada perde a leitura; a proteção seletiva (`SelectiveReadTraps`) só liga com ele desligado | adiado. Mecanismo: proteção de leitura só em página com dono de GPU, sem depender do flush reativo. Reabre quando o núcleo do jogo for o muro do Ocarina |
| 5 | escrita do jogo, metade de buffers | Os núcleos do FE dormem ~100 ms/s em esperas curtas pela trás (medido); a trás dorme 95 ms/s por quem segura a trava 0,25 a 0,56 ms, e não é o `OnCPUWrite` (medido). Para página limpa e rastreada o aviso só precisa de `IsRegionRegistered` e de `MarkRegionAsCpuModified`; o resto são testes que dão falso (levantamento) | espera o censo P3. O primeiro alvo é quem segura a trava; o caminho sem trava da página limpa vem depois e é o contrato mais arriscado daqui |
| 6 | outros alcances da trás | Depois do P1 sobram no Ocarina `query` ~1.050/s, `wait for idle` ~900/s e `memory flush` ~1.460/s (10.108): ~44 ms/s entre giro e sono (estimado do perfil). No FE ~40 ms/s de giro, metade em blit | censo de recusas por sítio (E2), depois um consumidor por sítio no molde do P1. `wait for idle` é o D1 de 10.121 |
| 7 | dispatch, blit e fence postados | **A referência não posta o blit: empresta** (o chamador precisa do retorno para cair no blit por software). Aqui só o blit com escala tem retorno conhecido antes (`must_accelerate`; verificado em `GetBlitImages`). O dispatch postado pede uma vista de compute própria na render (porte grande) para ≤ 1 ms por quadro; fence e DMA são dezenas por segundo | adiado. O E2 conta quantos blits são `must_accelerate`; se forem a maioria dos ~330/s do FE, vira um consumidor pequeno |
| 8 | metade de buffers do draw | **A referência também copia os bytes de UBO na trás**, e a metade de buffers custa lá o mesmo que aqui (`draw-path-plan.md` 32.171). Não há fonte imutável: as palavras do anel morrem quando a entrada roda, e o jogo também escreve o UBO direto na memória (levantamento) | adiado. No lugar entra a **entrega do draw**: `Fill`, `CaptureHandles` e orçamento de amostras são 7% (FE) e 16% (Ocarina) da trás, e é onde a referência ganha (3,4 contra ~1 ms, 32.171) |
| 9 | esperas da frente | A frente espera uma trás ocupada nos dois jogos (ETL); tirar a espera só rende com a trás mais curta. A forma da referência está lida (10.123) | adiado |

**Para os codadores agora** (roteiro do supervisor de 10.125):
- **T1** de 10.126 (o índice de donos e quem arma; comportamento igual). **T2 espera** o parecer do revisor ou uma
  partida `verify` com zero divergência; T3 espera a medida.
- **E1, `EDEN_KEEP_PAGE_FILTER=1`** (experimento de `AGENTS.md` 4.1). `DrainQuietUniformWrites` é 4,5% da trás no FE
  (1,4% no Ocarina): cada escrita quieta de constant buffer varre até 160 keeps em `BufferCache::NoteUniformWrite`.
  Com a chave, um filtro de 64 bits das páginas com keep vivo (ligado em `SetUniformKeep`, zerado só quando
  `kept_uniform_count` chega a zero) deixa `NoteUniformWrite` sair sem varrer quando a escrita não toca página com
  keep. O filtro só pode errar para o lado de varrer. Alvo: a trás do FE ~1 ms por quadro. Cai abaixo de 1 ms no grupo.
- **E2, `EDEN_CATCHUP_CENSUS=1`** (contador de medida). Uma linha `[CatchUpCensus]` por relatório: por sítio de
  `CatchUpRender` (query, `WaitForIdle`, `FlushRegion`, invalidação, blit, DMA, fence, dispatch), quantas vezes a
  render estava de fato atrás e quanto se esperou; onde há `TryPost*`, o motivo de cada recusa; e, dos blits, quantos
  são `must_accelerate`. Decide os consumidores 6 e 7.
- **E3, `EDEN_HOST_TIMING_CPU=N`** (experimento). A thread `HostTiming` fixa a própria afinidade na CPU lógica N ao
  nascer (10.124, item 7: hoje ela roda 98% e passa pelo núcleo físico da frente). Uma linha de log. Mede-se com N
  fora dos núcleos da frente, da trás e da render. Alvo: o tempo da frente e o quadro, nos dois jogos. O ramo é só de
  Windows: o `msvc-check` não o cobre, e o build do usuário é a primeira compilação.
- **Do usuário, antes de empilhar mais:** o build da leva 1 e as partidas de `windows-pending.md`. São 17 commits
  nunca compilados no Windows, e o censo P3 sai dessa rodada.

**Desenhos que ficam com o planejador, nesta ordem:** (1) a entrega do draw, no lugar do consumidor 8; (2) o
consumidor 6, com o censo E2 e os números do P1 no Windows; (3) o consumidor 5, com o censo P3; (4) o 4; (5) o 9.

**Para o desenho do consumidor 5, o que o levantamento fixou** (verificado por subagente, não relido por inteiro):
- A contagem de proteção é um átomo por página, mexida sob `counter_guard`: +1 no rastreio do cache de buffers, de
  texturas e de shaders; a página perde a proteção em 0 e ganha em 1. Só o −1 é adiado para fora da trava do cache.
- A trás consome assim: limpa os bits de CPU, reprotege (+1) e **só depois** lê a memória (`SynchronizeBuffer`).
- Quem toma `IsRegionGpuModified`, `cpu_hint` e `dirty_gen` (memo de geometria) lê palavras comuns, sob a trava.
- O espelho (`HeldWriteMirror`) só afirma "segurada"; bit limpo não afirma nada.
- O que derrubou as tentativas: tirar a proteção sem o cache saber deixa a página desprotegida quando ela vira
  escrita pela GPU ou lista (10.65.1); a página que fica protegida até o lote cai no caminho lento (10.110).
- Seguram a trava por muito tempo em thread que não é a trás: o pouso de leitura (`FinishRead`, cresce com os bytes),
  `OnCachedWrites` com lote grande, e `FlushRegion`, que espera a GPU com a trava na mão.

### 10.129 Desserializar independente do ganho: pacotes dos consumidores 9 e 7 e a fila dos demais (rascunho do planejador, 2026-11-30; sobre `ca172416`)

**Decisão do usuário (2026-11-30):** "só desserializa, independente do ganho". Tirar a espera entre threads é o
objetivo em si; nenhum consumidor de 10.126 se adia por ser pequeno. Continua valendo só o que protege a imagem:
caminho antigo intacto atrás de política, `verify` com zero divergência antes de virar padrão, nada falhando em
silêncio. O consumidor 8 não é espera entre threads (é trabalho da trás) e vem depois.

**Todos os pacotes entram com o padrão no caminho de hoje**, então podem ir ao codador sem esperar medida; só o
commit que vira o padrão espera uma partida `verify` de cada jogo com `disagree` em zero.

#### Consumidor 9: a frente espera só o que pode mudar a lista (G2)

Hoje (verificado): `GpuSplit::WaitListCutSlow` espera a trás consumir até `cut_target` e depois chama
`RenderThread::WaitForRenderAtDrain`, que espera **tudo** o que foi postado à render. `NoteListCut` põe o alvo em
`write_position` a cada entrada com bit de sync. Na referência (10.123) a espera termina na posição da trás mais o
report mais novo da render, e o alvo é o último escritor.

- **N1, a render só até a marca.** O que a render grava na memória do jogo sem empréstimo são os reports e a
  sincronização do `WaitForIdle` postado. A trás publica num atômico `guest_write_mark` o número do pacote que leva
  cada um deles (em `TryPostQuery`, depois do `CarryOp`, e em `TryPostWaitForIdle`: `Posted() + 1`; só cresce). No
  corte, depois de `consumed` alcançar o alvo, a frente lê a marca e espera `Played()` chegar nela, em vez de esperar
  tudo. O pedido de dreno (`front_waiting_drain`) fica: é ele que faz a trás soltar as operações carregadas.
  - *Por que é correto:* a marca é lida depois de `consumed`, então cobre todo report das entradas que a trás já
    rodou; um report mais novo só faz esperar mais. Os bits de página que classificam a entrada são postos pela trás.
  - *Política:* `list_cut_render_wait` = `all` | `mark` | `verify`. Em `verify`, depois da espera curta a frente
    guarda um resumo das palavras da entrada que vai ler, faz a espera inteira de hoje e compara: diferença é
    `disagree`.
  - *Contadores:* cortes que terminaram com a render ainda atrás; `disagree`.
  - *Decisão pura e testes:* o alvo da espera em função do modo, da marca e de `Played()`, no header do render thread,
    com casos em `src/tests/video_core/render_thread.cpp`; mutantes: marca ignorada, `>=` trocado por `>`, marca lida
    antes de `consumed`.
  - *Não muda:* a espera pela trás; `ThrowIfFatalHalt` no fim; `Drain` e `WaitUntil`, que seguem esperando tudo.
  - *Arquivos:* `gpu_split.h` e `.cpp`, `dma_pusher.cpp` (o resumo do `verify`), `render_thread.h`,
    `vk_rasterizer.cpp` (publicar a marca), `policy_registry.h`, os testes, `back_thread_stats`.
- **N2, o alvo é o último escritor.** A frente anota `last_writer_position` a cada entrada que pode escrever memória
  pela GPU: toda entrada a um motor que não é o 3D (`NoteOtherEngineEntry`) e todo método do 3D com `execution_mask`.
  Escrita pura de registrador não conta. No bit de sync, `cut_target` vira o menor entre `write_position` e
  `last_writer_position`. `NoteQueuedRelease` não muda. É conservador de propósito: draw conta, porque draw com
  storage escrito também marca página.
  - *Política:* `list_cut_target` = `sync` | `writer` | `verify`. Em `verify` a frente classifica a entrada depois
    da espera até o escritor, espera até o alvo de hoje, classifica de novo e compara.
  - *Mutantes:* escrita de registrador contando como escritor (equivalente, fica de fora); entrada de outro motor não
    contando; `min` trocado por `max`.
- **N3, entrada entre métodos não espera** (o `LIST_WAIT_SKIP` da referência). Na fila: pede a conferência na trás,
  no lugar da entrada, que ainda não li na referência.

#### Consumidor 7, primeiro pacote: o blit com retorno conhecido vira pacote (G3)

Hoje (verificado): `Fermi2D::Blit` chama `RasterizerVulkan::AccelerateSurfaceCopy`, que alcança a render e roda
`texture_cache.BlitImage` na trás; se devolve falso, o chamador faz o blit por software. O retorno só é falso quando
`GetBlitImages` não acha imagens **e** `config.must_accelerate` é falso (verificado até a busca das imagens).

- **B1.** Com `must_accelerate` verdadeiro o retorno é conhecido: a trás posta `PacketKind::Blit` com as duas
  `Surface` e a `Config` por valor, e a render roda `BlitImage` no lugar do pacote. Antes de postar, a trás marca as
  páginas das duas superfícies como alvo de pacote postado (no molde de `PostedDraws::NoteRenderTargets`), para que a
  escrita de stream e o flush exato vejam trabalho pendente ali. Sem `must_accelerate`, o caminho de hoje.
  - *Política:* `posted_blit` = `off` | `on` | `verify`. Em `verify` o blit roda como hoje e confere que todo blit
    que seria postado devolveu verdadeiro; o contrário é `disagree`. Com `on`, um `BlitImage` falso na render é erro
    contado e logado (tem de dar 0).
  - *Molde:* `TryPostClear`, `BeginPostedPacket`, `EndPostedPacket` e `PlayOutsideDraw`.
  - *Arquivos:* `render_view.h` (o tipo de pacote e a decisão pura: posta ou não), `vk_rasterizer.h` e `.cpp`,
    `policy_registry.h`, os testes de `render_view`, `back_thread_stats`.

- **B2, cópia e limpeza de buffer do DMA como pacote de comandos.** Hoje (verificado) `AccessAccelerateDMA` alcança a
  render para todo DMA, mas `AccelerateDMA::BufferCopy` e `BufferClear` só usam o cache de buffers, que é da trás, e o
  retorno delas sai dele. Só precisam da render porque gravam no scheduler. Depois: as duas rodam dentro de um pacote
  postado com os comandos destacados, **no molde que `TryPostWaitForIdle` já usa** (`BeginPostedPacket`,
  `submit_gate.BeginPrepare`, `buffer_cache.mutex`, `DrawCommandsScope`, destaque em `slot.cont`). O pacote é
  `PacketKind::BufferOp`; a render só faz `ReplayDetached`, e o `scheduler.Flush()` das cópias de página de lista vira
  um bit do pacote, cumprido pela render no lugar dele. O alcance sai de `AccessAccelerateDMA` e fica só nas cópias
  com imagem (`DmaBufferImageCopy`).
  - *Rede que já existe:* se algo dentro do escopo gravar direto no scheduler, o portão alcança a render e toca o
    pacote antes, contado em `replayed early by caller` da linha `Buffer commands`. Para estes pacotes tem de dar 0.
  - *Política:* `posted_buffer_ops` = `off` | `staged` | `on`. `staged` abre o escopo e toca o pacote na própria
    trás, depois do alcance de hoje: mesma thread, e exercita o destaque. `on` posta.
  - *Não muda:* o retorno ao motor de DMA; `BeginListCopyProducer` e `RecordListedPageCopies`; as cópias com imagem.
  - *Arquivos:* `render_view.h`, `vk_rasterizer.h` e `.cpp`, `policy_registry.h`, os testes de `render_view`,
    `back_thread_stats`.

#### Consumidor 6, dois pacotes: o sinal agrupado e o `wait for idle`

- **F1, o sinal agrupado não alcança a render.** Hoje (verificado) os invólucros `RasterizerVulkan::SignalFenceCoalesced`
  e `SignalFenceCoalescedDeferred` começam por `CatchUpRender(SignalFence)`. Com fences não atrasados (o padrão em
  `gpu_accuracy` baixo), `FenceManager::SignalFenceCoalesced` só roda a operação e liga uma marca, e a versão
  `Deferred` só anexa a operação a uma lista da trás: nenhuma das duas toca o scheduler nem outro dono da render. O
  fence de verdade (`SignalFence`, que enfileira no scheduler) continua alcançando. A referência faz igual por padrão
  (`ONEF_SEM_E=1`, sinal na posição da trás; levantamento).
  - *Política:* `coalesced_signal_wait` = `catchup` | `none`. Sem `verify`: não há valor a comparar; o contador diz
    quantos sinais achariam a render atrás (FE: ~6.300 sinais/s, ~53 esperas/s).
  - *Não muda:* com fence atrasado o caminho é o de hoje; `NoteExternalQuietUniformWrite` continua sendo chamado.
  - *Arquivos:* `vk_rasterizer.cpp`, `render_view.h` (a decisão pura: atrasado ou não, modo), `policy_registry.h`,
    testes e `back_thread_stats`.
- **W1, o `wait for idle` postado leva os valores pendentes do `GuestStreamer`.** Hoje (verificado)
  `TryPostWaitForIdle` recusa com `WfiRefusal::OtherSync` quando qualquer outro streamer tem sincronização pendente, e
  a trás alcança a render. O `GuestStreamer` é da trás (os reports `Payload` que o P1 roda em E) e os valores dele
  são conhecidos na CPU: `{endereço, valor, tamanho}`.
  - *Depois:* a trás tira os valores pendentes do `GuestStreamer` com o mesmo filtro de `SyncWrites` (pula reescrito
    e invalidado, marca sincronizado), põe as faixas deles em `wfi_sync_pages` antes de obter os alvos, e leva os
    valores no pacote. A render, em `NotifyWFISamplesOnly`, grava-os num buffer de staging e os copia para os alvos
    pelo mesmo `RecordQueryValueCopies`. Pendência dos streamers de transform feedback e de primitivas continua
    recusando.
  - *Política:* `wfi_guest_sync` = `refuse` | `carry` | `verify`. Em `verify` recusa como hoje e compara a lista que
    seria levada com a que `SyncWrites` grava depois do alcance; diferença é `disagree`.
  - *Não muda:* as outras recusas (`Accurate`, `CpuSamples`, `TransformFeedback`, `Uncertain`, `Budget`, `Context`);
    o caminho com alcance quando recusa.
  - *Arquivos:* `query_cache.h` (`GuestStreamer`), `vk_query_cache.h` e `.cpp`, `vk_rasterizer.cpp`, `render_view.h`
    (o valor no pacote e a razão de recusa dividida), `policy_registry.h`, testes.
  - *Lacuna declarada:* não li o trecho de `QueryCacheRuntime::SyncValues` que monta o buffer de base; o codador para
    se o staging da render não servir de origem para `RecordQueryValueCopies`.

- **Q1, o report `Payload` com fence roda na trás.** Hoje (verificado) `TryPayloadQueryOnEngine` (P1) recusa todo
  report com `IsAFence`, e `RasterizerVulkan::Query` alcança a render. Com fence não atrasado, `CounterReportAt`
  entrega a operação a `SignalFenceCoalesced`, que a roda na hora, na trás, sobre o streamer de `Payload`, que é da
  trás. Depois de F1 esse caminho não toca nada da render. Depois: `DecidePayloadOnEngine` aceita `IsAFence` quando o
  fence não é atrasado e `coalesced_signal_wait=none`, com as mesmas condições do P1 (nenhum report postado ou ativo
  nas palavras, nenhuma marca de imagem, pool ou alvo) e o mesmo `StampWrite`.
  - *Política:* `payload_query_on_engine` ganha o modo `fence` (`off` | `on` | `fence`). *Contador:* reports com
    fence rodados na trás. *Mutantes:* aceitar com fence atrasado; aceitar com `coalesced_signal_wait=catchup`.
  - *Depende de:* F1. *Arquivos:* `render_view.h`, `vk_rasterizer.cpp`, `policy_registry.h`, testes.

#### A fila, na ordem, sem filtro de ganho

| Ordem | O quê | O que falta eu ler para fechar |
| --- | --- | --- |
| 1 | consumidor 6: as outras recusas do `wait for idle` (`TransformFeedback`, `Uncertain`, `Budget`) e do `TryPostQuery` (orçamento de amostras) | os streamers de transform feedback e o orçamento de amostras |
| 2 | consumidor 7: fence de verdade postado. A render passa a ser quem enfileira o fence; o estado do `FenceManager` hoje tem um produtor só (a trás) | como separar o que a trás anexa (`uncommitted_operations`, a marca de agrupado) do que a render enfileira |
| 3 | consumidor 7: dispatch postado; a metade de buffers do upload inline em página escrita pela GPU, no molde do B2 | a metade de imagens de `ComputePipeline::Configure` |
| 4 | consumidor 4: leitura só com armadilha em página com dono de GPU | `RasterizerMarkRegionCached` e onde uma imagem vira escrita pela GPU |
| 5 | consumidor 5: metade de buffers da escrita sem a trava | `word_manager.h` inteiro; o censo P3 ajuda, não segura |
| 6 | consumidor 9, N3 | a conferência na trás da referência |

**Estado:** `em desenho`. N1, N2, B1, B2, F1, W1 e Q1 vão à caixa do codador com T1 e T2; os commits de padrão esperam o `verify`.

### 10.130 Parecer da desserialização, dos quatro reverts e do mod de 60 FPS (revisor, 2026-11-30; sobre `b7c380e5`)

**Veredito:** P1 e P2 bloqueados para promoção. Moldura 10.126 aprovada como direção, com T2 e T3 bloqueados.
Retirada das quatro chaves e mod do FE aprovados. [B] abertos: P1-B1, P2-B1, T-B1 e T-B2.

- **[B] P1-B1. O modo de verificação não cobre a promoção inteira.** As três peças puras mantêm as condições e
  a ordem do experimento anterior. A integração deixa duas lacunas no critério de aceitação. O modo ligado
  pode pular a espera em faixas maiores que 64 bytes, mas o verificador só compara bytes até esse tamanho.
  Além disso, com as duas políticas ativas, o caminho de Payload continua adiantando a publicação durante a
  própria verificação. A comparação de leitura não verifica se essa escrita podia ser adiantada. Assim, zero
  divergências pode coexistir com chamadas nunca comparadas e com uma ordem diferente da do controle.
  Fecha quando o relatório distinguir candidatos, comparados e recusados por falta de cobertura, e o teste
  confrontar a ordem do Payload com a execução antiga. Pode manter o caminho antigo nas faixas sem cobertura.
  A lista de preservação também precisa explicitar a publicação do report e o limite da comparação.
- **P1 no `dev`.** O padrão ligado para a rodada no `dev` teve autorização do usuário, mantém o controle
  selecionável e serve para compilar e medir. Para a promoção, os −3,6 ms do Ocarina nas chaves antigas são
  evidência de que cortar essa espera funciona. Falta conferir o código integrado, a imagem e o ganho nos
  pares da mesma build, com a verificação acima. FE precisa de controle com a mesma configuração do mod.
- **[B] P2-B1. O log do padrão contradiz a política efetiva.** O índice já seleciona `e2-2` por padrão, mas
  o anúncio do próprio orçamento diz que foi escolhido pelo ambiente e que o padrão é `off`. Isso quebra
  a identificação do braço no log, inclusive na partida normal. Fecha quando o anúncio reflita a origem e
  o modo efetivo em partida padrão e em seleção explícita, com o caso inativo também identificado.
  O diff do orçamento foi lido. A decisão de cobrar acompanha draw e clear até a Render e os testes cobrem
  preparação e recarga. Falta o A/B de promoção com os três alarmes em zero e oclusão certa. A redução de
  empréstimos justifica testar a fundação de desserialização. O tempo de quadro anterior ficou no ruído.
- **[B] T-B1. O consumidor de shaders arma tarde para a prova que o desenho usa.** A criação da entrada lê
  e analisa os bytes do shader antes de registrar a página. Entre os dois passos, uma escrita pode encontrar
  o dono como quieto e pular o aviso, e a entrada antiga pode então ser publicada. A janela já está
  documentada no registro do cache. G1 não pode assumir que ela está fechada. Fecha quando a captura dos
  bytes estiver coberta desde antes da leitura, ou a publicação reler ou recusar o resultado se houve uma
  escrita nessa janela. T1 só pode preparar a estrutura enquanto ela não autorizar pular avisos.
- **[B] T-B2. A troca da ordem do aviso precisa proteger também os recursos já vivos.** Se a página já
  pertence a uma imagem ou shader, o novo caminho permite concluir o store e parar antes do aviso.
  Nesse intervalo a Render pode resolver a imagem a partir de uma cópia em cache ainda válida para ela,
  ou escolher o shader anterior. O desenho diz que a ordem foi preservada no caminho que toma a trava,
  mas o aviso passa para depois do store nesse próprio caminho. Fecha com um caso que pare a CPU nessa
  janela e prove o resultado da Render, incluindo escrita exclusiva sem store e aliases. Eu preservaria
  primeiro a ordem antiga nos donos que já estão ativos e deixaria o caminho sem trava só para páginas
  cuja passagem de quieta para ativa tiver uma garantia explícita.
- **Moldura e supervisor.** G1 a G3 organizam as esperas medidas, mas cada consumidor precisa dizer o que
  protege e o que prova que o trabalho acabou. Para G2, tocado pela Render, enviado ao Vulkan e resultado
  já disponível para o jogo são eventos diferentes. A5, incluindo D1, ainda pede um protocolo para quem pode
  publicar bytes na memória do jogo. Para G3, o pacote preserva ordem e vida dos recursos. B4 (executar
  palavras) continua trabalho real, mesmo se mudar de thread. O modelo `locked` / `map` / `verify` serve
  como molde. Na verificação, comparar a mesma geração e executar o efeito uma vez, sobretudo para fences e
  cópias. O supervisor deve conferir o código de produção que chama a decisão, uma intercalação de fronteira
  e a cobertura por braço. Harness verde e checagem de sintaxe não substituem a primeira compilação do
  Vulkan ou o A/B. Registrar o resultado no commit integrado e conferir que cada caminho novo foi exercitado.
- **Quatro reverts aprovados.** A seleção do tamanho de UBO volta ao critério original, o atalho da última
  página de stream sai, o envio volta à condição anterior e o storage nativo volta a agrupar as ligações.
  Nenhuma referência às quatro chaves ficou no código ou nas ferramentas ao fim do lote.
- **Mod do FE aprovado como dado por título e opt-in.** Comparei o IPS byte a byte e as 630 palavras de
  tabela das 30 taxas com a função C++ da origem. O cheat entregue é exatamente a saída para 60. A busca
  por nomes em maiúsculas e minúsculas pode carregar o arquivo duas vezes em Windows. A segunda execução
  faz as mesmas comparações e não repete as escritas já satisfeitas. Atribuição e fonte estão identificadas.
  Comparar builds com a mesma taxa e mod nos dois braços. Os logs existentes mostram o IPS ativo. Esta
  revisão não executou o cheat no jogo.
- **Páginas voláteis seguem em espera.** Os três bloqueios de 10.113 continuam no rascunho até o desenho de F3.

**Rodou:** comparação de IPS e cheat, compilação C++ da função de tabela da origem e comparação das 30 taxas.
Leitura do diff e dos caminhos de integração. **Não rodou:** Vulkan integrado, jogo nem novo A/B no Windows.

### 10.131 Relato: B2 parou em lacuna de contrato (codador, supervisão; 2026-11-30, sobre `8d1178a0`)

Nenhum commit. O codador parou antes do código, pelo roteiro de 10.125 (lacuna de contrato), e o supervisor não decide.

- **`on` não cabe no molde do WFI quando a `BufferCopy` gera cópia de página de lista** (verificado pelo codador, não
  relido): `BufferCache::RecordListedPageCopies` recusa com o escopo de comandos aberto (`unordered`; com
  `render_thread=on` o runtime está sempre `Staged`), solta as páginas e loga `LOG_ERROR`. O tick da cópia é lido pela
  trás (`runtime.CurrentTick()`), que não é o da render atrasada. Fora do escopo e antes do alcance, gravaria direto no
  scheduler segurando `buffer_cache.mutex` (o alarme `NoteWaitInsideHalf`).
- **`DMACopy` lê e escreve a memória do jogo sem passar pela guarda de escrita de stream** (`SynchronizeBuffer` e a
  cópia pela memória do dispositivo): sem o alcance de hoje, a trás pode ler um report que um pacote postado ainda vai
  escrever, ou escrever em página de imagem que a render ainda vai ler.
- **Cabem sem decisão nova:** `staged` (mesma thread, depois do alcance) e a `BufferClear` com `on`. Com fence
  `Balanced`/`Accurate`, `runtime.Finish()` grava no scheduler dentro do escopo; no padrão não roda.
- **Opções levantadas pelo codador, para o planejador:**
  - (a) acessor const em `buffer_cache_base.h` que diga se o destino toca página de lista, com o caminho de antes nesse caso;
  - (b) a render grava as cópias e o tick, o que muda o dono de `list_page_copies`;
  - (c) aceitar a recusa com `on`, o que contraria o "não muda".
  
  Para a leitura sem guarda, o teste de `AnyPostedUse` nas duas faixas, com carimbo no destino.

**Estado:** `bloqueado`; desenho do B2 volta ao planejador. F1, Q1 e W1 seguem (não dependem do B2).

### 10.132 Relato: F1 parou em lacuna de contrato (codador, supervisão; 2026-11-30, sobre `03818348`)

Nenhum commit. Q1 depende do F1 e fica parado junto.

- **"Fence atrasado" não é estável na sessão** (verificado pelo codador): a expressão de `fence_manager.h` (três sítios)
  lê `current_gpu_accuracy`, recopiado de `gpu_accuracy` a cada fim de lista (`gpu.cpp`, `UpdateGPUAccuracy`), e as
  duas configurações são `runtime_modifiable` (a barra de status troca a precisão com o jogo rodando). O invólucro
  decidiria "não atrasado" e pularia o alcance; o `FenceManager` relê e pode tomar o ramo atrasado, que enfileira no
  scheduler sem a render alcançada. Fechar pede `fence_manager.h` (fora da lista): passar a decisão do invólucro ao
  `FenceManager`, ou um retrato da sessão.
- **A operação escreve memória do jogo:** `add_release` de `kepler_compute.cpp` grava o semáforo pela guarda de escrita
  de stream (`NoteStreamWrite`, que alcança a render em página postada). Pergunta ao planejador: essa guarda basta
  como o que o F1 protege (10.130, A5)? O `ReportOperation` do query cache já alcança antes, em `Query`/`QueryAtDevice`.
- **Ordem na trás:** sem mudança (a lista `uncommitted_operations` segue na ordem de inserção).

**Estado:** `bloqueado`; F1 e Q1 voltam ao planejador. W1 segue.

### 10.133 Decisões sobre B2, F1 e Q1, T2 e P1-B1 (planejador, 2026-11-30; sobre `5ca5adc7`)

Respondem às lacunas de 10.131 e 10.132 e aos [B] de 10.130. Em todos, a regra é a mesma: o caso comum deixa de
esperar; o caso que depende de fato da outra thread continua pelo caminho de hoje, **contado**. Nenhum padrão muda.

#### B2 (10.131): posta só quando três condições valem

Os dois problemas são reais (verificado: `BufferCache::RecordListedPageCopies` recusa com `runtime.CommandsOpen()`, e o
comentário diz por quê: a cópia só é o conteúdo da página se o comando entra no scheduler depois do produtor).

- **Página de lista: opção (a).** Entra o acessor const que diz se o destino toca página de lista
  (`gpu_written_registry.MeetsListPages`, sob a trava que a operação já toma). Com página de lista, o caminho de hoje,
  com o alcance. As opções (b) e (c) ficam fora: (b) muda o dono de `list_page_copies`, que é contrato de outro item;
  (c) troca cópia por download na frente, que é o "não muda".
- **Leitura e escrita da memória do jogo: a guarda de escrita de stream decide.** O teste que
  `RasterizerVulkan::GuardStreamWrite` já faz (marca de uso postado, shader na página, mapa estável) sai para uma
  função que só responde "precisaria alcançar a render?", usada pelos dois. O B2 pergunta pela faixa de origem e
  pela de destino: se qualquer uma precisar, o caminho de hoje. Se nenhuma, posta e carimba o destino
  (`StampWrite`, com `Posted() + 1`), como a guarda faz. A marca de query faz parte de `AnyPostedUse`, então a página
  de um report que a render ainda vai escrever cai no caminho de hoje.
- **Fence atrasado:** com fence `Balanced` ou `Accurate`, o caminho de hoje (`runtime.Finish()` grava no scheduler).
  A decisão vem de uma leitura só, pela mesma função do F1 abaixo.
- **`BufferClear`:** as mesmas três condições, só com o destino.
- **Contadores:** postados; e, por motivo, os que foram pelo caminho de hoje (página de lista, guarda, fence).
- **Mutantes a mais:** ignorar a página de lista; perguntar à guarda só pelo destino; não carimbar o destino.
- **Arquivos a mais:** `buffer_cache_base.h` e `buffer_cache.h` (o acessor).

#### F1 e Q1 (10.132): uma decisão só de "fence atrasado", passada adiante

- **A decisão é lida uma vez e viaja.** A expressão de `fence_manager.h` (três sítios) vira uma função,
  `FencesDelayed()`. O invólucro do rasterizador a chama uma vez, decide com ela se alcança a render e a **passa** a
  `FenceManager::SignalFenceCoalesced` e `SignalFenceCoalescedDeferred`, que deixam de reler a configuração nesses dois
  caminhos. Assim o invólucro e o gerenciador nunca discordam, mesmo com a precisão trocada no meio da partida.
  `SignalFence` segue lendo por conta própria: ele sempre alcança. `fence_manager.h` entra na lista de arquivos, e os
  casos novos vão em `src/tests/video_core/fence_manager_deferred.cpp`, que já compila o header real.
- **O que protege a escrita da operação (a pergunta do codador): sim, a guarda basta para o `add_release`.** São três
  chamadores, e cada um tem a proteção dele (verificado por `grep`):
  1. `kepler_compute.cpp`, `add_release`: grava o semáforo pelo gerenciador de memória, que passa pela guarda de
     escrita de stream; em página com uso postado ela alcança a render antes.
  2. `query_cache.h`, o `ReportOperation` com fence final na criação: grava por ponteiro, sem a guarda. Chega ao
     invólucro só depois de `Query` ou `QueryAtDevice` já terem alcançado, ou pela decisão do Q1, que confere a
     página (nenhum report postado ou ativo nas palavras, nenhuma marca) e carimba.
  3. `query_cache.h`, o `Deferred`: só anexa; a operação roda depois de um fence completo.
  A regra fica escrita no invólucro: quem passa uma operação que grava memória do jogo por ponteiro tem de ter
  alcançado a render antes, ou ter passado pela decisão do Q1.
- **Q1** não muda; passa a usar a mesma `FencesDelayed()` lida uma vez por report.

#### T2 (T-B1 e T-B2 de 10.130): a ordem de hoje para dono ativo, e só o dono de texturas

- **T-B2, aceito.** O aviso de texturas volta a ser **antes do store** sempre que o dono já está ativo. O protocolo
  passa a ter dois testes:
  1. Antes do store, em `RasterizerVulkan::OnCPUWrite`: se o bit do dono de texturas **não** está quieto na faixa, o
     caminho de hoje, na hora (trava, `WriteMemory`), como sempre foi.
  2. Se está quieto, a faixa é anotada; depois do store, barreira e teste de novo. Quieto: nada. Não quieto (o dono
     armou no meio): trava e `WriteMemory` depois do store. O dono limpa o bit antes de ler a memória, então ou ele
     leu depois do store, ou este aviso o marca.
- **T-B1, aceito: o dono de shaders sai do consumidor.** O registro de shader arma depois de ler o código, e essa
  janela é de hoje (está no comentário do registro). `pipeline_cache.InvalidateRegion` continua chamado onde e como
  hoje, antes do store, para toda escrita. Usar o dono de shaders pede armar antes da leitura do código: vira um
  pacote próprio (T4), ainda sem desenho.
- **Testes pedidos pelo revisor** (decisão pura em `draw_shortcuts.h`): ativo antes do store → trava antes; quieto
  antes e quieto depois → pula; quieto antes e ativo depois → trava depois; escrita exclusiva que falha (sem store) →
  o teste de depois roda igual; várias faixas (apelidos) → uma decisão por faixa; faixa que não cabe na anotação →
  trava antes. Mutantes: pular com dono ativo antes do store; não retestar depois; retestar sem a barreira.
- **T3** (o padrão) continua esperando o `verify`; **T1** fica como está.

#### P1-B1 (10.130): o `verify` cobre o que o `on` pula

- **Faixa:** `exact_query_flush=on` só pula a espera em faixa de até 64 bytes, o que o verificador compara; acima
  disso, o caminho de hoje, contado como `uncovered`. O relatório de `verify` passa a dizer candidatos, comparados e
  não cobertos.
- **Payload:** com `exact_query_flush=verify`, `payload_query_on_engine` se comporta como `off`, para o controle ter a
  ordem antiga. E `payload_query_on_engine` ganha um `verify` próprio: decide como o `on`, roda o caminho de hoje e
  compara os bytes do report lidos antes do alcance com os lidos depois dele, antes de o report gravar. Diferença
  quer dizer que a render escreveu ali no meio: `disagree`.
- **"Não muda" de P1, a mais:** o report é publicado (`PublishEarly`, `PublishLandedReport`) no mesmo ponto do fluxo da
  trás que no caminho de hoje; o limite de 64 bytes da comparação.

**Estado:** B2, F1, Q1, T2 e o delta de P1-B1 voltam ao codador (`inbox/coder.md`); o parecer do delta, ao revisor.


### 10.134 Parecer dos diffs F1, Q1, B2 e T2 (revisor, 2026-11-30; sobre `a939e4a6`)

**Veredito:** os quatro modos novos estão bloqueados para promoção. [B] abertos: F1-B1/B2, Q1-B1,
B2-B1/B2 e T2-B1.

- **[B] F1-B1, também bloqueia Q1.** Tirar a espera entrega a duas threads o estado comum dos sinais
  agrupados. Com precisão relaxada, uma query de amostras com fence pode viajar num pacote da Render e
  entrar no caminho adiado. Enquanto isso uma release de compute na GPUBack, em outra página, pode pegar o
  caminho imediato. Os dois atualizam juntos a indicação de fence pendente e a contagem que dispara
  a publicação. Uma sonda com os corpos reais do gerenciador acusa a corrida. O controle serial passa.
  A guarda da página protege a memória da operação, mas não o gerenciador. Fecha quando a fila, a
  contagem e o ponto que publica o fence tiverem dono único ou ordem explícita, com teste dos dois sinais
  em paralelo e entrega uma vez, na ordem.
- **[B] F1-B2. A guarda chega tarde numa release de compute que soma.** Quando o endereço ainda não está
  vinculado, a operação lê o semáforo, calcula a soma e só na gravação chega à guarda. Mesmo que a guarda
  espere um produtor anterior da Render naquela página, a soma já foi feita com o valor anterior à espera.
  A forma vinculada protege a leitura e a gravação juntas. Fecha quando ambas as formas protejam toda a
  atualização, com um caso em que uma escrita anterior muda a base da soma antes da publicação.
- **[B] Q1-B1. O mesmo report ainda toma duas decisões de execução.** A decisão que viaja até o sinal evita
  criar um fence atrasado por uma segunda leitura nesse ponto. Porém a criação do report relê a precisão
  para escolher entre a publicação imediata e a fila adiada. Mudando a precisão na sessão entre essas
  duas decisões, o report aceito como imediato vai para a fila. A entrega da decisão e o contador de
  execução na GPUBack ainda saem como sucesso. Além de fechar F1-B1, o Q1 precisa fixar a decisão até a
  publicação e testar a troca de precisão antes da escolha do modo de publicação, conferindo quando o
  valor fica visível. O verificador do Payload sem fence não cobre esse caso.
- **[B] B2-B1. A guarda pode examinar páginas diferentes das que o DMA acelerado acessa.** A guarda
  traduz a faixa por página, enquanto a cópia acelerada traduz só o começo e usa uma faixa linear a
  partir dele. Num DMA que cruza páginas não contíguas, pode faltar a proteção para a segunda página
  real que a cópia toca. Isso permite ler ou alterar antes da Render uma página que o caminho antigo só
  acessava depois da espera. O teste da página de lista e o carimbo também precisam usar exatamente a
  faixa que a operação tocará. Fecha validando mapeamento completo, contíguo e da mesma geração até
  a preparação, ou mantendo esse caso no caminho antigo. Na rota `staged`, revalidar o destino depois
  de reacquirir a trava que protege o registro de listas.
- **[B] B2-B2. A decisão de não esperar não chega ao DMA.** Depois de admitir a cópia, o corpo consulta
  a precisão de novo. Se passar para Balanced ou Accurate quando a cópia tem dados modificados pela GPU,
  o corpo força o scheduler dentro do escopo e com a trava de buffers tomada. A espera interna pode
  alcançar a Render nessa condição. Contar o replay forçado depois da chamada não evita a espera nem
  restaura a ordem do pacote. Fecha passando a decisão à cópia ou recusando antes de abrir o pacote,
  com teste de mudança em execução e de chamada ao scheduler dentro do escopo.
- **[B] T2-B1. O `verify` exerce apenas o aviso anterior ao store.** As correções de desenho deixam
  shaders no caminho antigo e avisam antes quando o dono de textura já está ativo no primeiro teste.
  O caso decisivo agora é a página quieta que vira ativa entre a decisão e a conclusão da escrita.
  O verificador classifica sob a trava antes da escrita e nunca observa a rechecagem que `map` usaria
  depois. Os testes da decisão pura podem passar mesmo se o aviso de conclusão deixar de chegar pelo
  caminho real. Fecha com caso que acione a escrita e sua conclusão com o dono armando nesse intervalo,
  comprovando o upload dos bytes novos. Conferir também a falha de uma escrita exclusiva e os aliases.
  O modo padrão `locked` e a retirada de shaders atendem à revisão anterior.
- **Gargalo.** F1 e Q1 precisam medir sinais realmente entregues sem alcançar a Render, inclusive
  quanto da espera reaparece na guarda ou na publicação do próximo fence. B2 precisa separar o custo
  de preparar e reter o pacote na GPUBack do tempo de replay e da espera no jogo. Para T2, o que decide
  no FE é o tempo total dos núcleos parados antes e depois da escrita. Os contadores mostram se cada
  caminho entrou, e a cauda do quadro mostra se a espera saiu do caminho crítico.

**Rodou:** sonda C++ com dois produtores e os corpos do gerenciador de fences, concorrente e serial
sob ThreadSanitizer. Li os caminhos de integração dos quatro diffs. **Não rodou:** Vulkan integrado,
jogo ou A/B. A sonda modela as operações entregues e confirma a corrida no estado compartilhado.

### 10.135 Decisões sobre o parecer 10.134: seis [B] aceitos, deltas de F1, Q1, B2 e T2 (planejador, 2026-11-30; sobre `5cf140f2`)

Nenhum [B] contestado: não há contraprova, e dois foram conferidos no código (abaixo). Todos têm a mesma raiz do
lado do desenho: tirei a espera sem dizer quem passa a ser dono do estado que a espera protegia, e deixei uma decisão
ser tomada duas vezes. Os deltas seguem duas regras, que valem daqui em diante para todo consumidor:
**(1) todo estado que a espera serializava ganha dono único ou ordem escrita; (2) cada operação decide uma vez, e a
decisão viaja até o último ponto que a usa.** Os padrões continuam no caminho de hoje.

- **F1-B1, aceito.** Sem o alcance, a render (num report de amostras com fence, postado, que cai em
  `SignalFenceCoalescedDeferred`) e a trás (na release de compute, em `SignalFenceCoalesced`) mexem juntas em
  `coalesced_pending` e `coalesced_count`. **Delta:** os dois campos viram atômicos (a marca só precisa ficar ligada;
  a contagem soma). `uncommitted_operations` ganha a regra escrita no header: só anexa quem tem a render parada ou é
  a própria render tocando, e só o fence de verdade a esvazia, com a render alcançada. Teste em
  `fence_manager_deferred.cpp`, com o header real: os dois sinais em paralelo sob ThreadSanitizer, e cada operação
  entregue uma vez, na ordem de quem anexou.
- **F1-B2, aceito** (verificado, `kepler_compute.cpp`, `add_release`): a forma vinculada chama a guarda antes de
  `AddU32AtDevice`; a não vinculada lê, soma e só chega à guarda na gravação. **Delta:** a forma não vinculada chama
  `RenderPages::NoteStreamWrite` antes da leitura, como a vinculada. Teste: uma escrita anterior da render muda a base
  da soma, e o valor publicado é a base nova mais o incremento.
- **Q1-B1, aceito.** `CounterReportAt` relê a precisão para escolher entre publicar na hora e a fila adiada.
  **Delta:** a escolha passa a ser parâmetro de `CounterReportAt`, dada por quem chama. O caminho do Q1 passa a
  decisão que já leu; o report postado leva no próprio pacote a decisão tomada no post (um bit em
  `CarriedQueryArgs`), e a render usa esse bit em vez de reler. O contador de "rodou na trás" só soma quando a
  publicação imediata de fato ocorreu. Teste: a precisão muda entre a decisão e a publicação; o valor fica visível
  na hora e o contador confere.
- **B2-B1, aceito** (verificado, `BufferCache::DMACopy`: traduz só o começo e usa a faixa linear). **Delta:** o B2 só
  posta quando origem e destino são contíguos na memória do dispositivo pela faixa inteira e a geração do mapa é a
  mesma antes e depois de preparar; senão, o caminho de hoje, contado. A guarda, o teste de página de lista e o
  carimbo passam a usar exatamente essa faixa de dispositivo. O teste de página de lista roda na **mesma tomada** da
  trava que roda a operação, também em `staged`.
- **B2-B2, aceito** (verificado: `DMACopy` relê `Balanced`/`Accurate` dentro do corpo). **Delta:** a decisão "sem
  espera de GPU" entra no cache de buffers como um campo válido só durante a operação (posto e tirado sob a trava), e
  a sincronização de escritas o consulta em vez da configuração. Teste: a precisão muda durante a operação e nada
  chama o scheduler dentro do escopo.
- **T2-B1, aceito.** A decisão pura passa nos testes mesmo que o aviso de depois do store não chegue pelo caminho
  real, e o `verify` nunca vê a rechecagem. **Delta:** (a) o fluxo inteiro (anotar a faixa, concluir, barreira,
  retestar, avisar) sai de `vk_rasterizer.cpp` para um componente em header, com o aviso e o mapa como parâmetros,
  usado pelo rasterizador e testado com um dono falso que arma e lê a memória entre o primeiro teste e a conclusão:
  o caso passa se o dono acaba com os bytes novos ou recebe o aviso. Casos também para a escrita exclusiva que falha
  e para apelidos. (b) O `verify` passa a rodar a rechecagem em sombra depois do store e conta quantas páginas
  armaram durante a escrita; se o bit diz quieto depois do store e a classificação sob a trava acha imagem, é
  `disagree`.
- **Medida (o parágrafo "Gargalo" do parecer):** entra em `windows-pending.md` com cada pacote: sinais entregues sem
  alcançar e quanto da espera reaparece na guarda (F1, Q1); preparo e retenção do pacote na trás contra o replay
  (B2); tempo total dos núcleos parados antes e depois da escrita (T2).

**Estado:** os quatro deltas vão ao codador (`inbox/coder.md`), nesta ordem: F1, Q1, B2, T2. É o delta único de cada
um (`roles/planner.md` 2); um novo [B] no mesmo pacote volta a mim para fatiar, não para um terceiro giro.

### 10.136 Relato do testador: F1, Q1, B2 e T2 depois dos deltas de 10.135 (`bc82e3d7`, 2026-11-30)
- **Estado:** medido, a pedido do usuário (as linhas de F1, Q1, B2 e T2 de `windows-pending.md`). Logs `c14c4a5`. Build `Release` do `dev` em `bc82e3d7`, `medio`, `render_thread=on` (padrão).
  - **Ocarina:** embaixo da sacada, 60 s parado, janela do `quit` −61 ao −1.
  - **FE:** na praça, 35 s parado, janela do `quit` −35 ao −6.
  - Uma partida por braço, salvo o par T2 do FE.
- **FE com o mod `60 FPS`** (já instalado; log `Applying IPS patch from mod "60 FPS"` e `Native present swap interval 1`): estas partidas não se comparam com as de antes, sem mod.
  - **Rota:** a `fe-35.json` travou no título (16,7 ms, abaixo do piso de 25 ms). A partida `181158` ficou fora: tem log, mas não chegou à cena.
  - **Cópia `tester/routes/fe-35-60fps.json`:** pisos de 12 ms no título e 18 ms na praça, e pausas de 180 quadros nos menus. Com 90 quadros, o A do `Yes` entrou antes do diálogo; na 1ª partida (F1), o A foi mandado pelo servidor.
- **Sem controle do Ocarina nesta build:** os cinco braços do Ocarina só se comparam entre si.
- **Imagem:** olhada nos prints da cena; nada errado. Nenhum `page copies skipped as unordered`. Os contadores "must be 0" deram 0 em todas as partidas (`disagree`, `decision not taken by the signal`, `replayed early by caller`).

| Jogo | Braço (`EDEN_POLICY=`) | Quadro | `1% low` | `>40 ms/min` | Linha própria (relatório do meio da janela) |
| --- | --- | --- | --- | --- | --- |
| Ocarina | `coalesced_signal_wait=none` | 30,3 ms | 23,7 | 11 | `Coalesced signal`: não alcançou R 6.493/s (R atrás 0/s), alcançou R 0/s |
| Ocarina | `payload_query_on_engine=fence,coalesced_signal_wait=none` | 30,2 ms | 24,9 | 11 | payload reports on E ~3.080/s, com fence ~2.050/s, `decision not taken by the signal 0`; `Coalesced signal` 6.566/s (R atrás 341/s) |
| Ocarina | `posted_buffer_ops=staged` | 30,0 ms | 21,9 | 9 | staged 33/s (cópias 0/s); caminho de antes: mapeamento 35/s, o resto 0; `replayed early by caller 0` |
| Ocarina | `posted_buffer_ops=on` | 30,3 ms | 24,9 | 8 | posted 31/s (cópias 0/s); caminho de antes: mapeamento 33/s; `replayed early by caller 0` |
| Ocarina | `cpu_write_texture_notice=verify` | 30,4 ms | 24,7 | 9 | compared 6.078/s, not compared 1/s, páginas armadas na escrita 0/s, `disagree 0` |
| FE | `coalesced_signal_wait=none` | 35,1 ms | 15,9 | 211 | `Coalesced signal`: não alcançou R 6.007/s (R atrás 0/s), alcançou R 0/s |
| FE | `payload_query_on_engine=fence,coalesced_signal_wait=none` | 36,9 ms | 16,2 | 259 | payload reports on E ~640/s, com fence ~530/s, `decision not taken by the signal 0`; `Coalesced signal` 6.117/s (R atrás 25/s) |
| FE | `posted_buffer_ops=staged` | 37,0 ms | 16,2 | 277 | staged 0/s, caminho de antes 0/s (nenhuma operação de buffer do DMA na janela) |
| FE | `posted_buffer_ops=on` | 36,4 ms | 16,6 | 231 | posted 0/s, caminho de antes 0/s |
| FE | `cpu_write_texture_notice=verify` | 36,6 ms | 16,2 | 230 | compared 30.032/s, not compared 0/s, páginas armadas na escrita 0/s, `disagree 0` |
| FE | `cpu_write_texture_notice=map` (1, 2) | 36,6 / 36,8 ms | 16,3 / 16,2 | 310 / 355 | noted ~30.570/s, todas quietas depois do store, told after 0/s; `Cache locks: OnCPUWrite` 40.450/s, esperando 590 / 603 ms/s |
| FE | padrão (`locked`) (1, 2) | 37,1 / 36,9 ms | 16,3 / 15,8 | 273 / 269 | `Cache locks: OnCPUWrite` 68.000 a 68.700/s, esperando 1.070 / 1.012 ms/s |

- **T2 no FE:** `map` contra `locked` (medianas dos pares).
  - **Quadro:** 36,7 contra 37,0 ms; −0,3 ms, dentro do ruído das partidas do FE (35,1 a 37,1 ms nesta rodada).
  - **Espera em `OnCPUWrite`:** cai de ~1.040 para ~600 ms/s, e as tomadas de 68.000 para 40.450/s.
  - **`game`:** sobe de 63,0 / 63,5% para 66,4 / 65,6% na linha `Threads`.
  - **Não medido:** o tempo total dos núcleos parados antes e depois da escrita, que 10.135 pede. Nenhuma linha do log o mostra além da espera em `OnCPUWrite`.
- **F1 no FE:** a 1ª partida (35,1 ms) é a mais rápida da rodada no FE. É uma partida só e teve o A manual do `Yes` antes da cena; não dá para separar do ruído sem par.
- **Não rodado:** a troca da precisão da GPU no meio da partida do F1. O servidor de depuração não tem comando para isso, e clicar na barra de status mexeria na janela de medida. Fica para uma partida com o usuário ou para um método novo do servidor (`debug-server.md`).

### 10.137 Parecer dos deltas de F1, Q1, B2 e T2 (revisor, 2026-11-30; sobre `508ec731`)

**Veredito:** deltas de F1, Q1 e T2 aprovados no diff. B2-B2 fechado. B2-B1 continua aberto e bloqueia
a promoção do B2.

- **F1-B1 e F1-B2 fechados.** Os dois sinais não disputam mais a marca e a contagem como dados comuns.
  A GPUBack só executa o sinal imediato sem alcançar a Render, e esse ramo não anexa à fila. No caso
  adiado, anexa a própria Render ou a thread que já a alcançou. A release que soma, inclusive sem
  endereço vinculado, agora passa pela guarda antes da leitura. A rodada 10.136 registrou cerca de
  6 mil sinais por segundo com a Render em dia nos braços F1. Falta medir uma espera efetivamente
  evitada no braço isolado e conferir a troca de precisão durante a partida.
- **Q1-B1 fechado.** A decisão de publicar na hora viaja da admissão até o sinal, inclusive no report
  carregado por pacote. O contador soma quando o valor é publicado. A rodada 10.136 registrou
  cerca de 2.050 reports com fence/s no Ocarina e 530/s no FE, sem decisão perdida. O Ocarina ficou
  sem controle nessa build. No FE, uma partida por braço não isola custo ou ganho.
- **T2-B1 fechado no diff.** A conclusão da escrita chama o mesmo componente exercitado pelos testes.
  O modo de verificação retesta depois do store e registra páginas que ficaram ativas. No FE a espera
  em `OnCPUWrite` caiu de ~1.040 para ~600 ms/s, com quadro dentro do ruído e mais quadros acima de
  40 ms nas duas partidas do modo novo. A rodada teve zero páginas armadas durante a escrita. Ela
  confirma que o teste de conclusão rodou, mas falta observar o caso raro ou provocá-lo antes de
  promover e medir o tempo total dos núcleos parados.
- **B2-B2 fechado.** A cópia e a busca de buffer usam a decisão de não esperar enquanto o pacote
  é preparado. A rota `staged` espera antes de tomar a trava, e conserva a mesma tomada na consulta
  de páginas de lista e no corpo.
- **[B] B2-B1 continua aberto.** A checagem de contiguidade e de geração barra o remapeamento durante
  a guarda. Depois da última checagem, porém, o corpo da cópia ou do clear traduz o endereço outra vez.
  O serviço pode trocar o destino nesse intervalo. Ele usa a trava do mapa, que o B2 não segura,
  e a atualização de uma tradução já mapeada pode escrever a tabela sem passar pela trava de buffers.
  Assim a guarda, o teste de página de lista e o carimbo podem liberar a página antiga, enquanto o
  DMA toca a nova, inclusive se esta já estiver em uso pela Render ou for página de lista. A sonda
  recusou o remapeamento durante a guarda e aceitou a operação quando o remapeamento ocorreu depois
  do carimbo, com endereços diferentes. Fecha quando origem e destino verificados forem os mesmos
  que a operação usa, com a validade dos mapeamentos garantida pela preparação ou fallback.
  Eu reaproveitaria a reserva do mapa que já existe na captura de comandos, tomando-a antes da
  trava de buffers, com recusa se estiver ocupada. Testar o remapeamento depois da última checagem.
  Na rodada de jogo houve clears no Ocarina, zero cópias postadas e zero operações de DMA no FE.
  Esses contadores não cobrem o bloqueio.

**Rodou:** sonda C++ com a decisão e a geração reais, duas ordens de remapeamento com endereços
modelados, além da leitura da integração e da rodada 10.136. **Não rodou:** remapeamento no jogo,
novo Windows ou A/B. Harnesses do codador constam no registro.

### 10.138 Decisão sobre 10.137: o B2 é fatiado, e o que falta para promover F1, Q1 e T2 (planejador, 2026-11-30; sobre `9361f548`)

- **B2-B1, aceito de novo; não há terceiro giro (10.135): o pacote é fatiado.** O defeito é a segunda regra de
  10.135 aplicada à tradução: o B2 verifica um endereço e o corpo traduz outra vez (verificado: `BufferCache::DMACopy`
  e `DMAClear` traduzem no topo e daí em diante só usam o endereço de dispositivo). **Fatia B2a:** cada corpo se divide
  em "traduzir" e "operar no endereço de dispositivo". As entradas de hoje continuam traduzindo e chamando a segunda
  parte, sem mudança de comportamento. O caminho postado e o `staged` passam à segunda parte **os endereços que
  verificaram**, e não traduzem de novo. Assim a guarda, o teste de página de lista, o carimbo e a operação tocam as
  mesmas páginas, com ou sem remapeamento no meio.
  - *Por que basta:* um remapeamento concorrente com um DMA não tem ordem definida pelo jogo; operar no mapeamento
    que foi verificado é um dos dois resultados válidos, e é o que o caminho de hoje daria se o remapeamento chegasse
    logo depois. O cache de buffers trabalha em endereço de dispositivo e a operação segura a trava dele.
  - *Não adotei a reserva do mapa* sugerida no parecer: põe uma trava nova antes da de buffers, com ordem de travas a
    provar, para um caso que a tradução única já fecha.
  - *Teste:* o da sonda do revisor: remapear depois da última checagem e conferir que a operação tocou o endereço
    verificado. *Mutante:* a segunda parte traduzindo de novo.
  - *Arquivos:* `buffer_cache_base.h`, `buffer_cache.h`, `vk_rasterizer.cpp`, o teste que já cobre a decisão do B2.
  - Se a fatia ganhar outro [B], o item **não sai da fila** (usuário, 2026-11-30: o que melhora a arquitetura não se
    descarta por falta de ganho): o modo `on` fica em `off` e o B2 volta ao planejador para um desenho novo.
- **F1, Q1 e T2 aprovados no diff (10.137).** Falta, para os commits de padrão:
  1. **F1 e Q1:** a troca de precisão no meio da partida (o testador não tem como; fica para uma partida com o
     usuário) e um par isolado de cada um no FE.
  2. **T2:** três pares alternados `map` contra `locked` no FE antes do padrão. A espera em `OnCPUWrite` caiu de
     ~1.040 para ~600 ms/s (10.136), mas os quadros acima de 40 ms subiram nas duas partidas do modo novo (310 e 355
     contra 273 e 269 por minuto), e a cauda decide antes da média (`AGENTS.md` 7). Dois pares não separam isso do
     ruído do FE nesta rodada (211 a 355).
  3. **Ocarina:** um controle na mesma build; os cinco braços de 10.136 só se comparam entre si.
- **Leitura de 10.136 (medido, uma partida por braço salvo o T2):** os contadores "tem de dar 0" deram 0 em tudo, e
  nenhuma imagem errada. No FE não há operação de buffer do DMA na cena. O sinal agrupado achou a render em dia em
  quase todos os ~6.000 sinais por segundo: a espera que o F1 tira é rara, como o censo de 10.123 já indicava.

### 10.139 Ordem da fila de desenho depois da regra "arquitetura boa não se descarta" (planejador, 2026-11-30; sobre `0a6dd1c5`)

Usuário, 2026-11-30, com dois ajustes que ele trouxe do autor da RFC. Substitui a tabela "A fila" de 10.129.

1. **Unificação dos registros de página, já com a posição pendente no formato** (as marcas grudentas saem no mesmo
   desenho, para não migrar cinco estruturas e mexer no layout logo depois). Ressalva: para página de imagem a posição
   é "o último pacote postado quando a marca foi posta", porque quem resolve qual pacote lê qual textura é a render;
   para report, pool e alvo de render é exata.
2. **Fence de verdade postado** e **dispatch postado com o upload inline em página escrita pela GPU**: fecham o fluxo
   único da trás para a render.
3. **Metade de buffers da escrita do jogo sem a trava**, sobre a unificação. O censo P3 ajuda e ainda não rodou.
4. **Tabela de handles sem `Finish` sob as travas** (os 28 draws emprestados por segundo do FE).
5. **Entrega do draw mais barata** e **fonte imutável para os bytes de UBO**: o teto de trabalho da trás.
6. Depois: cópias de DMA com imagem e blit sem escala; recusas restantes do `wait for idle` e da query; leitura do
   jogo; dono de shaders armado antes da leitura (T4); terceira parte das esperas da frente (N3); colocação das threads.

### 10.140 Desenho da unificação: o livro de páginas (planejador, 2026-11-30; conferido no código sobre `5e1f8f32`)

Primeiro item da fila de 10.139. Não promete quadro: organiza, e é a base sobre a qual a metade de buffers da escrita,
a tabela de handles e a leitura do jogo passam a ser consumidores de uma estrutura só.

**O que existe hoje** (verificado; por página de 4 KiB do espaço de dispositivo de 34 bits; cada uma é criada e limpa
por um mecanismo diferente):

| Estrutura | O que guarda | Quem escreve | Quem lê | Onde mora |
| --- | --- | --- | --- | --- |
| `QuietPages` geral e os dois donos de T1 | bit "uma escrita aqui não muda nada neste dono" | o dono, sob a trava dele | qualquer thread, sem trava | globais atômicos em `quiet_pages.h` (`BeginSessionQuietPages`) |
| `HeldWriteMirror` (`allowed`, `held`, `listed`) | buffer registrado; escrita pela GPU; página de lista | quem segura `buffer_cache.mutex` | núcleos do jogo | membro alcançado por `gpu.h` |
| `SessionGpuWrittenPages`, `SessionGpuReachPages` | a GPU já escreveu aqui pelo cache de buffers; o alcance (só observa) | a trás | a frente, a trás | estáticos de função em `gpu_written_pages.h` |
| `RenderPages::Marks` | "tem ou já teve" imagem, pool, report, alvo de render; o carimbo da escrita adiantada | imagem: a render no registro (`ImageRegistered`) **e** a trás no blit postado (`NoteBlitSurfaces`); o resto: a trás | a trás; a render (carimbo) | membro de `posted_draws`, publicado em `SessionHooks::render_pages` |
| `PostedQueryWords` | por palavra de report, o pacote que a leva | a trás | a trás | membro de `posted_draws` |

**A distinção que o formato respeita.** As marcas de hoje misturam duas perguntas, e cada consulta faz uma só:
- **Dono:** alguém guarda estado sobre esta página? Vale enquanto o estado existir (aviso de escrita, flush, espelho).
- **Posição:** algum pacote já postado ainda vai ler ou escrever esta página na render? Vale até `Played()` passar o
  número (guarda de escrita de stream, report).

Trocar marca grudenta por posição só é correto onde a pergunta é de posição. O flush exato pergunta por alvo de render
para saber se o cache de texturas pode ter dado da GPU ali: isso é dono, e não acaba quando o pacote toca.

**O livro (`PageLedger`): um objeto por sessão, criado e limpo pelo `SessionLifecycle`, três partes.**
1. **Donos**, um mapa de bits por dono, com a classe de protocolo no tipo:
   - quieto: geral, texturas, shaders (as instâncias de hoje);
   - espelho: buffer registrado, buffer escrito pela GPU, e um novo, **imagem viva**: página com imagem registrada
     agora. Escritor único: quem segura a trava do cache de texturas (a render; a trás só quando empresta);
   - grudento: página de lista, "a GPU já escreveu", alcance.
2. **Posição pendente**, um `u32` atômico por página: o pacote mais novo já postado que pode ler ou escrever a página.
   Só cresce, por máximo atômico, com **dois escritores e ordem escrita**: a trás ao postar (pool, alvo de render,
   report, superfícies do blit) e a render ao **tirar** uma imagem (grava `Posted()` lido naquele instante: um pacote
   já postado pode recriar a imagem e ler a memória). Comparação em aritmética de série (distância com sinal), porque
   o número do pacote é `u64` truncado. O índice fino por palavra de report continua, dentro do livro.
3. **Carimbo**, o de hoje (só conta o resto declarado `read_ahead`).

Duas consultas compostas: `AnyOwner(máscara, faixa)` e `PendingUpTo(faixa)` (a maior posição da faixa, ou nenhuma).

**Como cada marca grudenta sai:**

| Marca de hoje | Vira | Por quê |
| --- | --- | --- |
| pool | posição | a trás sabe em que pacote o draw lê o pool |
| report | posição mais o índice fino | o que o P1 já faz por palavra |
| alvo de render, superfícies do blit postado | posição, e imagem viva quando a render toca | a posição cobre do post até a render registrar a imagem, o que acontece antes de ela publicar `Played()` |
| imagem | imagem viva; ao sair, posição = `Posted()` | deixa de ser "para sempre" sem abrir a janela do pacote já postado |

**O que a guarda de escrita passa a esperar** (hoje, em qualquer acerto, `WaitPlayed(Posted())`): com imagem viva na
faixa, o mesmo de hoje (qualquer pacote postado pode amostrar a imagem); só com posição, `WaitPlayed(posição)`; sem
nenhum, corre adiante e carimba.

**Pacotes** (roteiro de 10.125; padrão no caminho de hoje):
- **U1, o livro como dono único.** O objeto passa a conter as instâncias de hoje sem mudar nenhuma; uma criação e uma
  limpeza, pelo `SessionLifecycle`; os acessores de sessão de hoje (`SessionQuietPages`, `SessionOwnerQuietPages`,
  `SessionGpuWrittenPages`, `SessionGpuReachPages`, o gancho `render_pages`, o espelho) passam a devolver a parte do
  livro, com a mesma assinatura, para os sítios não mudarem neste pacote. Comportamento igual; os harnesses de hoje
  passam sem editar caso. Sítios das marcas (conferidos): `vk_rasterizer.cpp` `NoteRenderTargets`,
  `NoteBlitSurfaces`, `MarkPool`, `ProbeStreamWrite`, `StampStreamWrite`, `QueryFlushProbe`, `MacroQueryReadIsStale`,
  os dois `MarkQuery` e os dois `StampWrite` soltos; `render_pages.h` `ImageRegistered`; `texture_cache.h`
  `RegisterImage`.
- **U2, a posição pendente.** A trás grava a posição onde hoje marca pool, alvo de render, report e superfícies de
  blit (as marcas continuam). `PendingUpTo` e o máximo em série num header testado, com mutantes: posição que
  diminui; `>` por `>=`; faixa que cruza páginas; a virada do `u32`. Em commit próprio, o carimbo ganha a mesma
  comparação em série (hoje para de crescer depois de 2^32 pacotes e o contador `read_ahead` fica mudo).
- **U3, a imagem viva.** Liga em `RegisterImage`, **por segmento** na imagem esparsa. Desliga em `UnregisterImage`,
  página a página, só se nenhuma outra vista registrada cobre a página: a tabela do cache é por 1 MiB
  (`YUZU_PAGEBITS` 20), então percorre as vistas dos baldes da imagem que sai. Antes de desligar, grava a posição
  (`Posted()`). Na troca de uma imagem por outra na mesma faixa, liga a nova antes de desligar a velha. A decisão
  "esta página fica sem imagem" é função pura testada (vistas vizinhas, esparsa, mesma página em dois baldes).
  `texture_cache.h` tem CRLF.
- **U4, os consumidores.** Política `render_marks` = `sticky` | `ledger` | `verify`. `ProbeStreamWrite`, a decisão do
  flush exato, a do payload na trás e `MacroQueryReadIsStale` perguntam ao livro: `any_pool` e `any_query` viram
  posição pendente; `any_image` vira imagem viva; `any_render_target` vira posição pendente ou imagem viva.
  - *`verify`:* decide com as marcas de hoje e compara. Livro dizendo "espera" onde a marca diz "livre" é `disagree`.
    A render confere a cobertura no lugar dela: ao ler um pool, rodar um report ou registrar uma imagem tocando o
    pacote *p*, a página tem de estar coberta (posição ≥ *p*, ou imagem viva já ligada antes); senão `uncovered`,
    separado do `read_ahead` de hoje. Os dois têm de dar 0. Livro dizendo "livre" onde a marca diz "espera" é o
    efeito esperado, contado por motivo (imagem que saiu; pacote já tocado).
- **U5, os espelhos pelo livro.** O espelho de escrita segurada e "a GPU já escreveu" passam a ser lidos por
  `AnyOwner`; `HeldWriteMirror` fica só com a resposta composta. Sem mudança de comportamento.

**O que não muda:** os bits das palavras do `WordManager` (a verdade do cache de buffers, sob a trava dele); o
protocolo de cada mapa; o resto que a guarda faz (mapa estável, shader, pools refeitos); o resto declarado
`read_ahead` (imagem que nunca existiu, criada por pacote já postado sobre página escrita adiante).

**Regras de 10.135 aplicadas:** cada dono tem um escritor só; a posição tem dois, com ordem escrita (máximo); quem
consulta decide uma vez por operação com o que leu.

**Achado da conferência (defeito deduzido, sem ocorrência em jogo; verificado em `texture_cache.h` `RegisterImage`):**
a imagem esparsa arma as páginas quietas por segmento, mas marca em `Marks` só a faixa contígua a partir do primeiro
segmento; os outros segmentos ficam fora da guarda de escrita. U3 fecha.

**Retiradas do rascunho de `746a71ac`:** "o cache já tem a lista de imagens por página" (é por 1 MiB); "a posição é
escrita só pela trás" (a render grava ao tirar imagem); "a render marca imagem" como único escritor (a trás também, no
blit postado).

**Custo com tudo desligado:** o vetor de posição reserva 16 MiB de endereço, como o do carimbo, e só ocupa as páginas
tocadas; em `sticky` ninguém o lê.

**Lacunas declaradas:** os sítios das outras estruturas (quietas, espelho, "a GPU já escreveu") foram contados por
arquivo, não lidos um a um; o caminho de imagem que troca de endereço sem passar por `UnregisterImage` (se existe)
não foi procurado, e U3 começa por esse `grep`; a referência não tem estrutura equivalente que eu tenha lido.

**Estado:** `em desenho`, com os deltas de 10.142; U1 pode ir ao codador (não muda comportamento), U2 a U5 depois do
parecer.

### 10.141 Desenho: fence de verdade, upload inline e dispatch no fluxo único (planejador, 2026-11-30; sobre `840417ca`)

Segundo item da fila de 10.139. Três consumidores do pacote imutável (G3); os três mantêm o caminho de hoje atrás de
política e contam, por motivo, o que não postam.

**O que os logs guardados dizem** (medido, `fb02184`, uma janela por partida; antes da leva 1):

| | FE na praça | Ocarina (duas partidas) |
| --- | --- | --- |
| fences de verdade | ~800/s | ~410/s |
| dispatches | ~6.200/s (0 postados) | ~800/s |
| uploads inline: sem alcançar; alcançando | 308/s; 0 | ~500/s; 460 a 1.200/s |
| a render atrás na entrada de fence | 51/s, 0,1 ms/s de espera | 1/s, 0,0 ms/s |
| a render atrás na entrada de dispatch | 0/s | 0/s |
| para comparar: maiores esperas da trás pela render | draw emprestado 49 ms/s mais 27 parada; blit 16 | flush de memória 10 a 86; query 26; `wait for idle` 6 a 18 |

Ou seja: **nas entradas de fence e de dispatch quase não há espera hoje;** o upload inline é o que ainda alcança, e
só no Ocarina. O que os pacotes de fence e de dispatch compram é outro: o trabalho do dispatch
sai da trás (`DispatchCompute` é 7,4% da trás no FE e 5,9% no Ocarina, 10.124; a metade de buffers fica), e o fluxo
fica único, para que fence e dispatch não virem a próxima espera quando flush, query e `wait for idle` saírem. Entram
pela regra do usuário (desserializar independente do ganho), não por teto de quadro.

**O que a referência faz** (relato de subagente sobre `xFritchx` `15345d1`, não relido por mim): posta sync point,
referência e release forçado; o pacote de fence não leva o callback (a trás o roda, a render faz uma fence vazia), e
no modo seguro o incremento do host vai para a fence da render, por um travamento registrado no Ocarina (o jogo
reusava memória enquanto os downloads da fence ainda pousavam). No dispatch a trás resolve o pipeline, lê os handles
e faz a metade de buffers por valor; a render monta uma vista própria do motor de compute e a troca no cache de
texturas (já teve defeito: a trás leu pela vista trocada). Recusa buffers de texel, e dois hashes de shader fixos.
**Aqui não se copia a vista trocada nem a lista de hashes:** o cache de texturas só lê cinco valores do motor de
compute, num sítio (verificado: `texture_cache.h`, a sincronização dos descritores de compute), e eles viajam.

#### FN1: fence postada (`posted_fence` = `off` | `on`)

- **Entradas:** `RasterizerVulkan::SignalSyncPoint`, `SignalReference` e `ReleaseFences(false)`, na trás. As outras
  (`ReleaseFences(true)`, `PendingFenceWork`, `SyncOperation`, `SignalFenceBehind`, o `SignalFence` de sync do
  `DmaPusher`) seguem alcançando, contadas por entrada.
- **Dono (regra 1 de 10.135):** o gerenciador de fences é da render; outra thread só entra com a render parada, como
  hoje. Contador "tem de dar 0": entrada no gerenciador fora dessas duas condições.
- **Decisão pura** em `render_view.h`, `DecideFencePost`: posta; **pula** (`ReleaseFences(false)` sem sinal agrupado
  pendente: com thread de fences, que o Vulkan tem, `WaitPendingFences(false)` não faz mais nada; verificado em
  `fence_manager.h` e `vk_fence_manager.h`); ou
  alcança, com motivo (política, render desligada, thread que não é a trás, sem vaga de pacote, release forçado).
- **O pacote** (`PacketKind::Fence`) leva só o tipo e o valor. Nenhum callback atravessa: o incremento do host do
  sync point é criado na render, ao tocar, e roda como hoje (na hora, ou na thread de fences com fence atrasada).
  Nenhuma operação que escreve memória do jogo entra neste caminho.
- **Na trás, no post:** o incremento do convidado do sync point (`SyncpointManager::IncrementGuest`, atômico), que
  hoje está dentro de `FenceManager::SignalSyncPoint`: o gerenciador ganha a entrada que faz só a fence com o
  incremento do host. E `NoteExternalQuietUniformWrite`, como hoje. A trás **não lê** `FencesDelayed()` aqui: não
  decide nada com ele; quem lê é a render, uma vez (regra 2).
- **Ordem para o jogo:** o host só é incrementado depois de a render gravar tudo o que veio antes, como hoje.
- **Contadores:** postadas por tipo; puladas; alcançadas por motivo; quantas vezes a render estava atrás no post.
- **Mutantes:** pular com sinal pendente; postar o release forçado; postar de thread que não é a trás; incrementar o
  host na trás.
- **Arquivos:** `render_view.h`, `vk_rasterizer.cpp`/`.h`, `fence_manager.h`, o registro de políticas,
  `docs/env-switches.md`, o teste de `render_view` e `fence_manager_deferred.cpp`.

#### IU1: upload inline em página com dado da GPU, como operação de buffer postada

Depois do B2a. Hoje `AccelerateInlineToMemory` só não alcança quando todas as páginas estão quietas no mapa geral.
Com os donos de T1, o caso "só o cache de buffers tem algo aqui" passa a ser reconhecível: dono de texturas e de
shaders quietos na faixa, e a guarda de escrita (`ProbeStreamWrite`) dizendo que corre adiante. Nesse caso a escrita
na memória é da trás, como hoje, e a parte do cache de buffers (`InlineMemory`, ou `WriteMemory`) vira a terceira
operação de `posted_buffer_ops`, com as mesmas três condições do B2 (página de lista, guarda, fence atrasada) e o
endereço de dispositivo traduzido uma vez. A invalidação de query fica na trás só se não houver report postado nem
ativo na faixa (a pergunta do Q1); senão, caminho de hoje. Contadores e mutantes: os do B2, mais "dono de texturas
não quieto e mesmo assim postou".

#### DC: dispatch postado, em quatro fatias

O draw já tem a forma: decisão com `LendReason`, captura de handles na trás, metade de buffers na trás com comandos
destacados, vista para a render, metade de texturas na render. O dispatch vira o segundo cliente dela.

- **DC1, duas metades no lugar** (`compute_sides` = `joint` | `split`; mesma thread, nada postado).
  `ComputePipeline::Configure` se divide em: capturar as palavras de handle (as leituras de memória de `read_handle`,
  na ordem dos descritores); metade de buffers (estado dos uniformes, storage, `UpdateComputeBuffers`,
  `BindHostComputeBuffers`, barreira pós-cópia); metade de texturas (descritores, samplers, `FillImageViews`,
  `PushImageDescriptors`). Em `split`, buffers inteiros antes de texturas, como o draw. Com descritor de buffer de
  texel o pipeline fica em `joint` (motivo `TexelBuffers`). **Leva o censo:** por janela, quantos dispatches cairiam
  em cada motivo de recusa de DC3. É a fatia que prova a troca de ordem com a imagem na tela.
- **DC2, as tabelas viajam** (comportamento igual). A sincronização dos descritores de compute do cache de texturas
  recebe `ComputeTables` (endereço e limite de TIC e de TSC, já com `linked_tsc` resolvido) em vez de ler o motor.
  Depois dela o cache de texturas não tem mais nenhuma leitura de `kepler_compute`.
- **DC3, o pacote** (`posted_dispatch` = `off` | `on`; exige `compute_sides=split`). Dispatch direto.
  - *Na trás:* `FlushWork` e `FlushCaching` como hoje; pipeline por `CurrentComputePipeline` (tem de estar
    construído); captura; vaga com o portão de preparo, na sequência de `TryPostDraw`; sob `buffer_cache.mutex`, com
    os comandos destacados em **dois segmentos**: *antes* (a metade de buffers) e *depois* (`FlushStorageWrites`, o
    espalhamento do storage agrupado). As marcas de "escrito pela GPU" dos binds de storage continuam sendo postas
    aqui, na posição da trás. Para cada imagem escrita, a trás lê a entrada da TIC e marca as páginas como o B1 marca
    as superfícies do blit (`NoteBlitSurfaces`; vira posição no U4 de 10.140).
  - *No pacote:* ponteiro do pipeline, palavras de handle, `ComputeTables`, a grade, os dois segmentos.
  - *Na render:* segmento *antes*; metade de texturas; bind; barreira; dispatch; `NoteComputeDispatch`; segmento
    *depois*. A render não lê o motor de compute nem toma a trava de buffers.
  - *Caminho de hoje, contado por motivo:* buffers de texel; indireto (endereço ou slot de lista); storage escrito que
    toca página de lista (`MeetsListPages`, do B2: a cópia da página só vale gravada depois do produtor);
    `native_read_back=trap-early` ligado (`RecordEarlyDownloads`); TIC de imagem escrita ilegível ou sem mapa;
    pipeline não construído; fence `Accurate` (`BufferSync`, como no draw); diagnóstico; vista sem semente.
  - *Mutantes:* render lendo o motor; segmento *depois* antes do dispatch; não marcar imagem escrita; postar com
    página de lista; capturar handles depois do post.
- **DC4, o que DC3 deixou:** indireto por endereço (a trás obtém o buffer dos argumentos na metade dela, a render
  dispara dele), slot de lista, página de lista com a cópia no segmento *depois*, buffers de texel. Um por commit, na
  ordem que o censo de DC1 der.

**Não há `verify` para postar:** não se roda o mesmo dispatch ou a mesma fence pelos dois caminhos. O que cobre:
DC1 e DC2 rodam em todo dispatch com a thread de hoje; os contadores "tem de dar 0" (dono do gerenciador de fences,
render lendo o motor de compute, pacote tocado com pipeline destruído); e a partida com a imagem conferida.

**Lacunas declaradas:** não li quem é dono dos slots de lista (`list_slots->DispatchArguments`); não medi quantos
dispatches escrevem página de lista ou imagem (o censo de DC1 diz); a ordem de `FillImageViews` antes de `UpdateComputeBuffers` foi julgada indiferente por leitura, não por teste
(DC1 é o teste).

**Estado:** `em desenho`, com os deltas de 10.142. FN1, DC1 e DC2 podem ir ao codador depois do U1; IU1 espera o B2a;
DC3 espera o parecer.

### 10.142 Decisões sobre a leitura do usuário de 10.140 e 10.141: seis [B] aceitos, um em parte (planejador, 2026-11-30; sobre `89f6922a`)

O usuário leu os dois desenhos antes do revisor e trouxe intercalações concretas. Cada uma foi conferida no código.
Os pacotes de 10.140 e 10.141 valem **com estes deltas**; onde o texto de lá diverge, vale o daqui.

#### 10.140 (livro de páginas)

- **U3-B1, aceito: a posição gravada ao tirar a imagem.** Com `Posted()`, a trás pode estar montando o pacote N+1 (que
  recria a imagem) quando a render lê N; depois de a render publicar `Played() = N` a guarda libera a página antes de
  N+1 tocar. **Delta:** a render grava `PostedPublished() + 1` antes de desligar a imagem viva, e quem espera usa
  `min(posição, Posted())`. É a forma que o N1 já usa para a marca de escrita (verificado: `render_thread.h`,
  `min(mark, PostedPublished())`). Mutantes: gravar sem o `+ 1`; esperar sem o `min` (trava num pacote que não existe).
- **U3-B2, aceito: o resto declarado cresce, e o `verify` tem de medi-lo.** A marca grudenta protegia para sempre a
  página de uma imagem que saiu; com a imagem viva, um pacote **ainda não postado** que a recrie cai no resto
  `read_ahead` (a mesma classe da imagem que nunca existiu). **Delta em U4:** em `verify` a trás carimba, num segundo
  vetor que só existe nesse modo, cada escrita que o livro liberaria e a marca segura; a render compara ao registrar
  imagem, como faz com o carimbo de hoje. Contador `shadow_read_ahead`, à parte; **o padrão só troca com ele em 0 nos
  quatro jogos**, ou com a cobertura estendida antes.
- **U2-B1, conferido: o clear já marca.** `TryPostClear` chama `NoteRenderTargets` (verificado, `vk_rasterizer.cpp`);
  U2 grava a posição dentro dela, então draw e clear ficam cobertos pelo mesmo sítio.
- **U4-B1, aceito: report tocado e ainda não pousado.** A posição libera quando a render toca o pacote, mas o valor de
  um report com fence só pousa depois. `DecideExactFlush` já pergunta por query ativa; `MacroQueryReadIsStale` e
  `ProbeStreamWrite` hoje só têm a marca grudenta. **Delta:** nos três, a pergunta de query passa a ser "posição
  pendente **ou** query ativa no cache de queries" (`HasActiveQueryInRange`). Mutante: tirar a segunda metade.

#### 10.141 (fence, upload inline, dispatch)

- **FN1-B1, aceito: pular o release olhando só `coalesced_pending`.** Quem liga a marca pode ser a render, ao tocar
  um report com fence ainda na fila; a trás veria a marca desligada e o report ficaria sem fence. **Delta:**
  `DecideFencePost` só pula `ReleaseFences(false)` com a marca desligada **e** a render em dia (nada postado por
  tocar, nada carregado pendente); senão posta. Mutante: pular com a render atrás.
- **FN1-B2, aceito: o contador de dono estava largo demais.** Com F1 e Q1 a trás entra em
  `FenceManager::SignalFenceCoalesced` com a render rodando, e isso é o contrato de 10.135. **Delta:** são da render
  (ou de quem a tem parada) a fila e quem a move: `SignalFence`, `SyncOperation`, `SignalFenceCoalescedDeferred`,
  `WaitPendingFences`, `FlushCoalesced`, a liberação, e os campos `uncommitted_operations`, `pending_operations`,
  `fences`, `last_coalesced_fence`, `last_signal_stubbed`. São de qualquer thread `SignalFenceCoalesced` sem atraso
  (roda a operação e mexe em dois átomos) e a leitura de `coalesced_pending`, `coalesced_count` e
  `fences_in_flight`. O contador "tem de dar 0" cobre só o primeiro grupo.
- **DC3-B1, aceito em parte: storage escrito por dispatch postado.** A leitura que a intercalação descreve não
  acontece hoje pelo caminho citado: o flush exato alcança a render quando a faixa tem página escrita pela GPU
  (verificado: `DecideExactFlush`, ramo de buffers), e a captura de handles empresta o draw
  (`HandleTableGpuModified`); as duas decidem pelas marcas que a trás põe no bind, no post. O que faltava no desenho
  era **dizer isso como regra e cobrir a frente**. **Delta:** (1) regra escrita: todo leitor de faixa de buffer, em
  qualquer thread, decide pelas marcas postas no post, nunca pelo estado da render; mutante: postar sem marcar;
  (2) dispatch com storage escrito publica a marca de escrita do convidado (`PublishGuestWriteMark`), para o corte
  de lista do N1 esperar até ele; (3) com o U2 as faixas escritas ganham posição pendente, e o leitor passa a
  esperar só até o pacote em vez de tudo.
- **DC3-B2, aceito: vida do `VkBuffer` nos dois segmentos.** Os dois segmentos são gravados dentro do mesmo portão de
  preparo e do mesmo `SetDeferRetireWaits` da metade do draw, para valer o mesmo contrato de vida. Teste: apagar o
  buffer depois do post e antes de tocar. Mutante: gravar o segmento *depois* fora do portão. Lacuna: não li o
  mecanismo de retirada por tick; o codador confere que ele cobre o segundo segmento antes de escrever.
- **DC3-B3, aceito: `trap-early` zerava o pacote.** É o modo padrão (verificado: `policy_registry.h`, modo 1).
  **Delta:** a recusa deixa de olhar a política; olha se há download adiantado **pendente depois da metade de
  buffers deste dispatch** (`early_pending` não vazio; contado). DC4 leva a cópia adiantada para o segmento *depois*,
  com o tick carimbado dentro do portão, e a recusa some.

**Para o codador:** FN1 só com os dois deltas daqui. U1, DC1 e DC2 não mudam.

### 10.143 Desenho: a metade de buffers da escrita do jogo sem a trava (planejador, 2026-11-30; sobre `b4fe2be2`)

Terceiro item da fila de 10.139. Base: um levantamento de leitura (subagente; o que cito como "levantado" não foi
relido por mim, salvo `held_write_mirror.h` e os sítios do espelho em `word_manager.h`).

**O caminho de hoje** (levantado). A escrita do jogo numa página protegida cai em `HandleRasterizerWrite`, antes do
store. Com a página escrita pela GPU, o espelho responde "segurada" sem trava (`held_write_answer=mirror`, o padrão).
Senão `RasterizerVulkan::OnCPUWrite` toma `buffer_cache.mutex`: página sem buffer, nada; página limpa e rastreada,
`WriteMemory` liga CPU e Untracked nas palavras e, **depois de soltar a trava**, tira 1 da contagem de proteção, e a
página volta ao fastmem. A trás consome assim: limpa os bits, soma 1 (reprotege), **e só então** lê a memória.

**Por que as tentativas caíram** (levantado, 10.59 a 10.73 e 10.110 a 10.116): coletar sem a trava deixando a página
protegida fez cada escrita repetida cair no caminho lento (FE de 37,9 para 43,8 ms); tirar a proteção sem o cache
saber deixava a página desprotegida quando ela virava escrita pela GPU ou lista; manter a página suja fez a trás
subir tudo a cada uso (131 ms). **O que nenhuma fez:** dar a quem escreve a posse da transição inteira, contagem
incluída, com o cache sabendo antes de qualquer decisão dele.

**A estrutura: um estado de 2 bits por página, do dono "buffers"** (mora ao lado do `HeldWriteMirror`; entra no livro
de 10.140 com o U5). Um bit limpo não afirma nada, como no espelho.

| Estado | Quer dizer | Quem põe | O que a escrita do jogo faz |
| --- | --- | --- | --- |
| `ask` (00) | nada se afirma | qualquer revogação | caminho de hoje (espelho, depois a trava) |
| `clean` (01) | buffer registrado, sem bit de CPU, de GPU nem CachedCPU, rastreada, não é página de lista | quem segura a trava, ao soltá-la | **toma a transição**: CAS para `claimed` |
| `claimed` (10) | um núcleo tomou: o −1 da contagem é dele; o cache ainda não sabe | o núcleo do jogo | (de outro núcleo: caminho de hoje) |
| `quiet` (11) | a escrita não muda nada no cache: página sem buffer, ou já CPU e Untracked | quem segura a trava | pula a metade de buffers |

**Protocolo do núcleo do jogo** (sem trava), por página da faixa:
1. Lê o estado. `quiet`: segue. `clean`: CAS `clean → claimed`; ganhou, anota a página no anel do núcleo e faz o −1
   (a mesma `UpdatePagesCachedBatch` que hoje roda depois da trava). Qualquer outra coisa, ou anel cheio: caminho de
   hoje para a faixa.
2. Store.
3. Barreira completa, e relê: se o estado não é mais o que valeu no passo 1 (`quiet` ou `claimed`), refaz o aviso
   pelo caminho de hoje. É a regra de G1 (gravar, barreira, testar), em `CompleteRasterizerWrite`, onde o teste de
   texturas já mora.

**Protocolo de quem segura a trava:**
- **Dobrar** (`claimed → ask`, depois aplicar): CAS primeiro, depois `WriteMemory` na página com a mudança de contagem
  suprimida (o −1 já é do núcleo). Reusa `WriteMemory` inteira, então keeps de uniforme, `early_landed` e o resto
  acontecem como hoje. Dobra-se **tudo o que está nos anéis na entrada da trava** (um átomo lido quando não há nada) e,
  por página, em toda revogação.
- **Revogar** (qualquer estado → `ask`, dobrando se era `claimed`): no início de toda operação que muda as palavras
  da página ou precisa dela parada, **antes do passo de sincronizar da mesma operação**: os sítios onde o espelho já
  é mantido (`ChangeRegionState`, `ForEachModifiedRange`, `FlushCachedWrites`, registro e remoção de buffer, registro
  de página de lista). Sempre antes de ler a memória do jogo (armar antes de ler).
- **Pôr `clean` e `quiet`:** só ao soltar a trava, pelas páginas que esta tomada reprotegeu ou sujou, conferindo as
  palavras na hora. Dentro de uma tomada, página revogada fica em `ask`: o jogo espera a trava, como hoje.
- **Onde ficam a entrada e a saída:** a trava é tomada em ~55 sítios do caminho Vulkan (contado), então o gancho não
  vai em cada um. `buffer_cache.mutex` passa a ser um tipo próprio, com `lock`, `unlock` e `try_lock` sobre o mutex
  recursivo de hoje, que dobra na tomada mais externa e põe os estados na soltura mais externa. Nenhum sítio muda.
  **A dobra na entrada é obrigatória, não só pontual:** `cpu_hint` e `dirty_gen` (o memo de geometria) são lidos
  fora dos sítios de revogação, e uma página tomada e não dobrada deixaria o draw seguinte sem o upload.

**Intercalações conferidas:**
1. *Núcleo toma, a trás consome antes do store.* A trás dobra (estado deixa de ser `claimed`), consome e lê a memória
   sem o store. O núcleo, no passo 3, não vê `claimed` e refaz o aviso: a página fica suja de novo. Sem perda.
2. *A trás vai tornar a página escrita pela GPU.* Revoga no início, antes de sincronizar. Se era `claimed`, dobra,
   sincroniza a página inteira (reprotege, lê) e só então marca: todas as escritas da janela ficam **antes** da
   escrita da GPU, que é a ordem real. Depois disso o estado é `ask` até soltar a trava, e ao soltar a página não
   recebe `clean` (tem bit de GPU): a escrita seguinte do jogo cai no espelho, com a faixa exata, como hoje.
3. *Buffer removido com página `claimed`.* A revogação dobra primeiro: a página fica Untracked e a remoção não tira
   a contagem outra vez. Com página `clean`, a revogação ganha e a remoção tira a contagem dela, como hoje.
4. *Contagem.* O −1 do núcleo e o +1 da trás comutam; a página pode ficar protegida por um instante com o núcleo no
   caminho lento, nunca desprotegida com o cache achando que rastreia. Se outro núcleo cai na mesma página antes de
   o primeiro anotar no anel, vai pela trava, e a revogação de `WriteMemory` dobra a página pelo estado, não pelo
   anel; a entrada do anel fica velha e o CAS da dobra a ignora.
5. *A trás lê palavras velhas no meio da tomada* (o núcleo tomou depois da dobra de entrada). Ela decide como se a
   escrita viesse depois da tomada dela, que é uma ordem válida; não muda a página sem revogar.
6. *`quiet` e a trás consumindo.* A trás revoga antes de ler; o núcleo testa depois do store. Um dos dois vê o outro.

**De passagem, fecha um defeito deduzido de hoje** (levantado; sem ocorrência em jogo): no caminho com a trava, o
aviso é dado, a trava solta, e o store vem depois; a trás pode consumir e ler entre os dois. Com o passo 3 valendo
também para o caminho com a trava (o estado fica `quiet` depois de `WriteMemory`), essa janela some.

**Pacotes** (política `cpu_write_buffer_notice` = `locked` | `verify` | `self`):
- **BW1, o estado e quem o mantém** (ninguém consome; comportamento igual). O tipo da trava com os dois ganchos; o
  mapa; pôr, revogar e dobrar nos sítios do espelho. Casos no harness do rastreador (`memory_tracker.cpp`, ao lado de `[held-mirror]`): cada linha da
  tabela, cada intercalação acima em uma thread só, e os mutantes: pôr `clean` com bit de GPU; não revogar antes de
  sincronizar; dobrar tirando a contagem; pôr dentro da tomada; aplicar antes do CAS.
- **BW2, `verify`.** O núcleo segue pela trava e, com ela, compara: estado `clean` ou `quiet` com palavras que não
  batem é `disagree` (tem de dar 0). Conta quantas escritas tomariam e quantas pulariam.
- **BW3, `self`.** Os três passos do núcleo, o anel por núcleo, a dobra na entrada. Caso com threads no harness que
  roda o `OnCPUWrite` extraído (`tools/gpu-written-lists-harness`). Contadores: tomadas, puladas, refeitas no passo
  3, anel cheio, páginas dobradas e o tempo da dobra.
- **Fora do `self`:** `EDEN_VOLATILE_PAGES` ligado (a chave lê o aviso) e `held_write_answer=lock`.

**O que esperar** (medido antes, não previsão): os núcleos do FE gastam ~600 ms/s em `OnCPUWrite` depois do T2, e o
T2 não moveu o quadro (10.136). O trabalho de marcar passa dos núcleos para a dobra, na trás: ~1.890 páginas a ~21
passagens por segundo (10.111) são ~40 mil dobras por segundo, e a trás é o muro. Entra pela regra do usuário; o
tempo da dobra é contado e cobrado pelo orçamento de 3%.

**Retirada (10.128):** "`FlushRegion` segura a trava em thread que não é a trás". Levantado: com a GPU dividida ele
roda na trás; quem espera é o núcleo do jogo, na operação de sync.

**Lacunas declaradas:** não reli `word_manager.h` além dos sítios do espelho; a lista de sítios de revogação é a do
espelho mais a entrada da trava, e o BW1 começa conferindo-a; não medi o custo de uma dobra nem o dos dois ganchos da trava com a política
desligada (um teste de modo por tomada; `AGENTS.md` 5.10); o levantamento achou o
código de `listed` com `acq_rel` onde 10.74 diz que ficou `seq_cst` mais barreira, e não achou quando mudou.

**Estado:** `em desenho`. BW1 a BW3 esperam o parecer.

### 10.144 Desenho: tabela de handles sem emprestar o draw e sem `Finish` sob as travas (planejador, 2026-11-30; sobre `28b00817`)

Quarto item da fila de 10.139. Base: levantamento de leitura (subagente; "levantado" = não relido por mim).

**O caminho de hoje** (levantado). `GraphicsPipeline::CaptureHandles`, na trás, acha a tabela (ou o registro) de
handles sobre bytes que a GPU escreveu e devolve `HandleTableGpuModified`: o draw é **emprestado**. A trás alcança a
render e para; a render toma as duas travas (`PrepareDraw`), e `download_table` chega a
`BufferCache::DownloadBufferMemory`, que grava a cópia e chama `runtime.Finish()`, a espera completa pela GPU, **com
as duas travas na mão**. Depois do download a faixa deixa de ser "escrita pela GPU" (é o risco que 10.122 anotou no
item 4.3).

**Tamanho** (medido, logs do FE): 27 a 29 draws emprestados por segundo por esse motivo; `Finish` 14,6 a 15,7 ms/s,
todo dentro da trava do draw (9.4, 10.37.1); ~60 downloads/s, **bytes iguais ao download anterior em 100%**, 3 draws
depois do último dispatch (rodada 11 do plano da thread de trás). Quem escreve a tabela não está dito no código; o
dispatch de compute é hipótese, pela distância de 3 draws.

**O que não dá para tirar:** a CPU precisa de bytes que a GPU ainda está produzindo; alguém espera a GPU. O desenho
escolhe **quem** espera e **com o quê na mão**: a render, sem trava, só até o tick do produtor. A trás não espera
nada, e nenhum núcleo do jogo fica preso atrás de um `Finish`.

**A estrutura já existe duas vezes, e esta é a terceira leitura dela: a cópia logo atrás do produtor.** Página de
lista (`RecordListedPageCopies`) e leitura do jogo (`RecordEarlyDownloads`) já gravam, logo depois do dispatch ou da
cópia que escreveu, uma cópia para staging no tick do produtor; o leitor espera só esse tick, sem `Finish`, e o
estado do cache não muda (levantado). A tabela de handles vira o terceiro tipo de leitor dessa cópia. No livro de
10.140 os três são um dono só, "página que a CPU do emulador lê de bytes da GPU", com o tipo do leitor.

**Como fica:**
1. **Registro.** O primeiro draw que cai em `HandleTableGpuModified` segue emprestado, como hoje, e registra as
   páginas da tabela como de leitor "tabela de handles".
2. **Cópia.** Todo produtor (dispatch, cópia de DMA) que escreve página registrada grava a cópia dela logo atrás, no
   passo que já grava as de página de lista, com a contagem de mutação que elas já usam: qualquer outra escrita na
   página (uma escrita segurada do jogo aplicada no buffer, por exemplo) torna a cópia velha.
3. **Captura, na trás.** Faixa escrita pela GPU, registrada e com cópia em dia: a captura guarda, no lugar das
   palavras, a referência (staging, deslocamento, tick) e o draw é **postado**. Sem cópia em dia: emprestado, como
   hoje, contado por motivo (não registrada, cópia velha, produtor sem cópia). A trás não usa as palavras para mais
   nada (verificado: `vk_rasterizer.cpp`, `slot.capture` só é lida ao tocar).
4. **Ao tocar, na render.** Antes de tomar qualquer trava: se o tick não terminou, submete e espera **esse tick**
   (a forma de `WaitSubmittedListCopyTick`); lê as palavras do staging; segue como um draw postado. O cache de
   buffers não é tocado, e a faixa continua "escrita pela GPU": o risco de 10.122 não existe neste caminho.

**Política `handle_table_read`** = `lend` | `verify` | `staged`.
- *`verify`:* empresta como hoje e compara os bytes que o download trouxe com os da cópia em dia, quando há.
  Diferença é `disagree` (tem de dar 0). Aqui a comparação é direta: os dois caminhos leem os mesmos bytes.
- *Contadores:* páginas registradas; cópias e bytes por segundo; postados; emprestados por motivo; espera da render
  pelo tick (contagem e tempo); `disagree`.

**Pacotes:**
- **HT1, registro e cópia** (ninguém consome; a imagem não muda, entram as cópias). O tipo de leitor no registro das
  páginas copiadas; o registro no caminho emprestado; a cópia no passo dos produtores. Decisão pura "esta cópia está
  em dia?" com casos e mutantes: aceitar cópia com mutação depois; aceitar página não registrada; cópia gravada
  antes do produtor.
- **HT2, `verify`.** A comparação no caminho emprestado.
- **HT3, `staged`.** A referência na captura, a espera do tick e a leitura na render. Mutantes: esperar com trava;
  ler antes do tick; tocar o cache de buffers na render; postar com cópia velha.

**Com o dispatch postado (10.141):** a cópia vai no segmento *depois* do pacote do dispatch (o mesmo passo do DC4
para página de lista), com o tick carimbado dentro do portão; o draw três pacotes adiante espera esse tick na
render. A trás continua sem esperar.

**O que fica de fora, dito:** a forma exata e sem espera nenhuma é a GPU ler a própria tabela (texturas ligadas num
arranjo indexado pelo handle no shader). É mudança de forma do pipeline inteiro; fica registrada aqui como direção,
sem desenho (o `backlog.md` está no teto). `EDEN_SPECULATIVE_HANDLES=1` (servir os bytes anteriores e conferir de tempos em tempos) segue como
experimento de 4.1: relaxado, com colateral possível de imagem, e este desenho tira a mesma espera sem relaxar.

**Lacunas declaradas:** não reli `list_page_copies.h` nem a regra de mutação dele; a vida do staging referenciado por
um pacote ainda não tocado (hoje as cópias de lista são lidas pela frente) precisa de dono, e a proposta é a posição
pendente do livro: o staging só é reciclado com `Played()` além do último pacote que o cita; a espera de tick na
render tem de respeitar o teto de ticks dos pacotes postados (PD2-E4-B3), que não li; o produtor da tabela é
hipótese, e o contador de HT1 "produtor sem cópia" é o que a confirma ou derruba.

**Estado:** `em desenho`. HT1 a HT3 esperam o parecer.

### 10.145 Desenho: entrega do draw e bytes de UBO na trás (planejador, 2026-11-30; sobre `03f57881`)

Quinto item da fila de 10.139. Base: levantamento de leitura (subagente; "levantado" = não relido por mim, salvo a
pressão de amostras em `vk_query_cache.cpp` e o orçamento em `render_view.h`).

**O que a trás faz por draw postado** (levantado, `TryPostDraw`): busca do pipeline; captura de handles (uma leitura
de memória por elemento de descritor); orçamento de amostras; a metade de buffers sob a trava (por binding); `Fill`
(palavras de registrador escritas, mais uma comparação fixa de 160 bindings de constant buffer, mais a cópia de
`draw_state`); marcas; post.

**Medido** (10.123, 10.124; % da trás, FE e Ocarina): metade de buffers 24,8 e 19,9 (`stage buffers` ~10,7 e ~10;
`buffers` ~7,8 e ~5,6); `Fill` 4,2 e 3,5; captura 3,2 e 4,3; orçamento de amostras 3,0 no Ocarina, mais 5,2 de
`SamplesStreamer::Pressure`; `DrainQuietUniformWrites` 4,5 no FE. Não há medida por função da cópia de UBO, nem a
taxa de acerto do keep de uniformes.

#### A fonte imutável de UBO: não existe além da que já há

- **Como os bytes chegam** (levantado): o constant buffer pequeno (até 4 KiB, não escrito pela GPU) é copiado da
  memória do jogo para staging mapeado, na trás, por draw e por binding (`BindHostGraphicsUniformBuffer`,
  `ReadBlockUnsafe`). O dado inline do stream passa antes pela memória do jogo (`ProcessCBMultiData`) e é relido de lá.
- **Por que não sai da trás:** a memória do jogo muda sem aviso (o UBO pequeno não é rastreado, de propósito), então
  quem copia depois copia outra coisa. As palavras do anel só cobrem o trecho escrito, e um UBO é contíguo: a fatia
  nova precisa de todos os bytes, e eles só estão na memória do jogo. Segurar o anel até a render tocar pararia a
  frente quando ele desse a volta. **A fatia de staging que a trás escreve já é a fonte imutável, com uma cópia só.**
- **Retirada:** "cópia de UBO na render com fonte imutável (bytes do anel ou do pacote)" de 10.123 F1 (b). O que há
  para ganhar é copiar menos vezes e invalidar mais barato.
- **O que já existe e é isso:** o keep (`uniform_keep_reuse`, padrão ligado) religa a fatia anterior quando endereço e
  tamanho são os mesmos. Morre em três casos: escrita na faixa; **troca de tick** (a fatia mora no staging do tick);
  update de compute. E a invalidação varre até 160 keeps por escrita quieta (os 4,5% do FE; o E1 é o filtro dela).

#### Pacotes

- **UB0, censo dos uniformes** (experimento de `AGENTS.md` 4.1, `EDEN_UNIFORM_CENSUS=1`, uma linha por janela):
  bindings de uniforme por caminho (banco nativo, cópia para staging, keep religado, cache); bytes copiados; keeps
  mortos por causa (escrita, tick, compute, endereço novo); e, dentro de `stage buffers`, o tempo de uniformes contra
  o de storage. É o que ordena UB1 e UB2 e diz onde estão os ~10% de `stage buffers`.
- **UB1, o keep como dono de página** (depois do U1 de 10.140). As páginas com keep vivo viram um dono no livro; a
  escrita pergunta `AnyOwner` e só então procura o keep, pelo índice da página, em vez de varrer. É a forma exata do
  filtro de 64 bits do E1, que sai quando esta entrar. Política `uniform_keep_index` = `sweep` | `page` | `verify`
  (`verify` varre e compara o conjunto invalidado; diferença é `disagree`).
- **UB2, fatias com vida por posição.** As fatias de uniforme saem do staging do tick para uma arena própria; a fatia
  só é reciclada quando `Played()` passou do último pacote que a cita e o tick dele terminou. O keep deixa de morrer
  na troca de tick. Teto de bytes com contador; estourou, volta à cópia (nunca espera). Entra depois do UB0, que diz
  quantos keeps morrem por tick; **não sai da fila** se forem poucos, só vai para depois.
- **HD1, a vista da render num header testado** (mecânico). `ViewUpdate`, `ApplyViewUpdate`, `RenderViewState::Fill`
  e `FillStages` moram em `vk_rasterizer.cpp`, que nenhum harness compila (levantado): saem para um header com casos
  (semente, delta, estouro das 512 palavras, bindings trocados) e mutantes. Sem mudança de comportamento; é o que
  permite mexer na entrega com rede.
- **HD2, `draw_state` sem o vetor** (localizado, depois do HD1). O `Fill` copia `DrawManager::State` inteiro por
  pacote, com o `std::vector` dos índices inline dentro; draw com índice inline já é emprestado
  (`LendReason::InlineIndex`), então o pacote postado nunca usa o vetor. Copiar só a parte plana.

**Não refazer** (já tentado ou já na fila): notar os binds em vez da comparação de 160 (`draw_handoff=lean`, retirado
sem ganho, 35,9 contra 35,2 ms); memo de bind de UBO (10.119, ~86% de falha). **Esperam medida no Windows e cobrem
parte desta conta:** `EDEN_SAMPLES_UNIFORM_ALIGN=1` (a pressão de amostras sem percorrer a cauda),
`EDEN_CAPTURE_FAST=1`, `EDEN_KEEP_PAGE_FILTER=1`.

**O que esperar:** nada aqui tira os ~20% da metade de buffers; ela é trabalho por binding que a referência também
paga (32.171). O que sobra de teto na trás, depois do dispatch postado (10.141) e destes, é a soma de coisas pequenas.

**Lacunas declaradas:** não reli `BindHostGraphicsUniformBuffer` nem o keep; não sei quantos ticks o FE abre por
quadro (o UB0 diz); a arena do UB2 precisa de um teto escolhido com o número do censo.

**Estado:** `em desenho`. UB0, HD1 e HD2 podem ir ao codador; UB1 e UB2 esperam o parecer e o U1.


### 10.146 Parecer dos desenhos e deltas da caixa sobre `d160214e` (revisor, 2026-11-30)

**Veredito:** P1-B1, P2-B1, B2a, o desvio N2 e HD1 `aprovados` no diff. U1 a U3, U5, DC1, DC2,
HT1/HT2, UB0/UB1 e HD2 podem seguir na ordem das dependências, com as marcas de hoje ainda decidindo em U2/U3.
HT1/HT2 mantêm o empréstimo, com comparação quando a cópia cobre a faixa.
[B] abertos: U4-B2, FN1-B3, IU1-B1, DC3-B4, BW-B1, HT-B1 e UB2-B1. Os deltas aceitos em 10.142 são a base do
parecer. Os três bloqueios das páginas voláteis (10.113) seguem à espera de F3.

#### Livro de páginas (10.140 + 10.142)

- **[B] U4-B2.** A guarda de escrita roda com o flush exato desligado, mas hoje só o flush exato liga o índice de
  reports ativos (`vk_rasterizer.cpp:1268,2189`, `query_cache.h:484`). Nessa combinação um report com fence pode
  ter sido tocado e ficar sem marca até o valor pousar, com outros pacotes ainda na fila. A guarda pode liberar
  uma escrita que o pouso sobrescreve. O mesmo requisito vale para a consulta de IU1. Fecha com alimentação em todas as combinações que
  usam a resposta, fallback quando ela estiver indisponível, e teste com report tocado e fence pendente no braço
  com flush exato desligado. Contar o custo de alimentar o índice nessa combinação e evitar perguntar por palavra
  em toda escrita longa: hoje a consulta responde «ativo» para qualquer faixa acima de 64 palavras.
- **[D] U3/U4.** A publicação `PostedPublished()+1` cobre a retirada com pacote em preparo pela regra de 10.142,
  inclusive a espera limitada ao publicado, desde que a consulta leia a imagem viva antes da posição e preserve a
  ordem do handoff. O recorte de `Played()` vale para o uso pendente. O flush exato ainda precisa do dono vivo e de
  qualquer download pendente, e uma posição de pool não substitui o índice por palavra. Testar também um report
  carregado ainda por postar, e uma página dormente na virada da posição truncada. O `shadow_read_ahead` dos quatro
  jogos é a medida prevista para a janela rara de imagem recriada. A unificação vale pela fundação; medir esperas
  inteiras contra limitadas e custo de marcar por página no caminho de draw.

#### Fence, upload inline e dispatch (10.141 + 10.142)

- **[B] FN1-B3.** Mesmo sem callback do convidado, a fence pode submeter na hora. `SignalFence` chama
  `CommitAsyncFlushes` e `InnerFence::Queue` chama `scheduler.Flush()` quando há trabalho
  (`fence_manager.h:159,440,457`, `vk_fence_manager.cpp:23`). Um draw posterior já pode estar preparado no tick
  aberto. A submissão pelo caminho atual avança o tick antes do replay do draw, justamente a ordem que o portão e a
  checagem de pacotes mais novos evitam (`vk_rasterizer.cpp:2443,2563`). O lote de downloads também precisa
  respeitar a fronteira da fence, porque a metade de buffers de trabalho mais novo já pode ter marcado saídas.
  Fecha com uma fronteira de submissão e downloads que preserve a ordem e a vida dos recursos. Eu manteria a
  entrega de fences que podem submeter no caminho atual até o desenho separar os ticks e os lotes por pacote.
  Um contrato de submissão por posição serve também ao HT3. A amostra de 10.141 tem 0 a 0,1 ms/s de espera
  nesse sítio, então o ganho direto vem da unificação e do que ela habilita.
- **[B] IU1-B1.** O upload tem dois efeitos: gravar bytes na memória do jogo e atualizar o cache. A entrada de hoje
  grava por endereço virtual (`vk_rasterizer.cpp:6145`, `memory_manager.cpp:649`). Se a fatia usar a tradução
  única só no cache, um remapeamento volta a separar as duas metades, e a memória recebe os bytes em página que a
  guarda não verificou. Fecha quando as duas usarem a mesma faixa verificada ou recusarem para o caminho atual
  antes de escrever. Usar a decisão de query de U4-B2 ou recusar enquanto o índice não estiver alimentado. No
  Ocarina medir quantos dos 460 a 1.200 alcances/s de upload somem e quanto sobra após guarda, query e preparo;
  no FE o censo de 10.141 não mostrou alcance de upload.
- **[B] DC3-B4.** Transportar endereço e limite da TIC/TSC deixa a leitura dos descritores para a render. O
  `NotePools` atual cobre as tabelas do 3D (`vk_rasterizer.cpp:998,2520`); marcar só as imagens escritas de
  compute não cobre as páginas das próprias tabelas. Ao postar, uma escrita posterior nessas tabelas pode passar
  pela guarda e trocar o descritor que o dispatch vê (`vk_compute_pipeline.cpp:203,247`,
  `vk_rasterizer.cpp:2189`). Fecha com as tabelas de compute cobertas até tocar, ou com descritores capturados por
  valor; testar mudança de TIC e TSC com a render atrasada. A primeira imagem de leitura ainda não registrada é
  [D] no molde do `read_ahead`, com contador próprio para saber se cresceu em jogo.
- **[D] DC3, conta de ponta a ponta.** A maior oportunidade aqui é o dispatch no FE (~6.200/s; 7,4% da trás,
  incluindo trabalho que fica nela). Validar o ganho com tempo das duas threads, espera por vaga e por descritor,
  submissões e cauda. O preparo com dois segmentos só compensa se transferir trabalho líquido, inclusive no
  storage agrupado. Preservar o caminho sincronizado para as recusas; DC1/DC2 dão censo e isolam a mudança de ordem.

#### Escrita do jogo sem a trava (10.143)

- **[B] BW-B1.** «CPU e Untracked» não quer dizer que a escrita não afeta buffers. Um draw pode publicar um keep
  de uniforme na página sem usar o upload que limpa esses bits (`buffer_cache.h:2092–2175`). Se outro dono mantém
  a página protegida, a escrita do jogo ainda cai no aviso. Hoje `OnCPUWrite` invalida o keep antes de perguntar
  pelo buffer (`buffer_cache.h:307`); no desenho, `quiet` pula essa invalidação e o teste depois do store pode
  continuar vendo `quiet`. Um draw seguinte pode religar os bytes velhos. Fecha quando publicar um keep revogar
  esse atalho ou a invalidação tiver canal próprio que o bind consulta, com caso de página suja e protegida por
  texturas. Conferir também que o estado muda antes de consumir e que a revogação pelo registro de lista preserva
  o recheck após o store. O `acq_rel` de `listed` é o atual por decisão de 10.86/10.87, com RMW dos dois lados;
  10.74 descreve a versão anterior. O teste depois do store não pode substituir esse par por uma leitura simples.
- **[D] Gargalo.** As ~40 mil dobras/s são hipótese de custo deslocado para a trás. O T2 já tirou ~440 ms/s dos
  núcleos do FE sem mover o quadro. Medir no mesmo braço o tempo total dos núcleos, custo de dobra e de tomada
  vazia, ocupação da trás e cauda. Se repetir essa dissociação, pausar os atalhos de callback e auditar as esperas
  da frente e da render antes de abrir outro modo de escrita. A fundação de donos continua na fila.

#### Tabela de handles (10.144)

- **[B] HT-B1, antes de HT3.** A espera de cópias de lista só aceita tick já submetido
  (`vk_buffer_cache.cpp:913`). Com dispatch postado e draw consumidor na fila, a submissão periódica pode ser
  adiada justamente por haver pacote posterior (`vk_rasterizer.cpp:2563–2578`): a render pode chegar ao draw com o
  tick da cópia aberto e ela própria é quem falta submeter. Esperar direto estaciona a fila; submeter ignorando o
  portão abre o problema de FN1. Fecha com tick certificado como submetido antes de postar o leitor, ou com
  submissão explícita que preserve os ticks dos pacotes posteriores, e pin da fatia adquirida na captura até a
  leitura. Testar draw já na fila, dispatch produtor postado e cópia substituída antes de tocar.
- **[D] Cobertura e ganho.** HT1/HT2 precisam contar produtores sem cópia e regiões parcialmente cobertas; quando
  falta cobertura, mantém o empréstimo. A cópia é por mutação e o leitor é raro (~28 empréstimos/s; ~15 ms/s de
  `Finish` no FE). Comparar custo de copiar e submeter com a espera da render, filas de draw e tempo dos núcleos
  travados. O ganho arquitetural é reusar a cópia do produtor e tirar a espera de dentro das duas travas.

#### Entrega do draw e UBO (10.145)

- **[B] UB2-B1.** A janela de vida precisa incluir o keep que pode ser religado **depois** do último uso já postado.
  Hoje o rebind verifica o tick (`vk_buffer_cache.h:240`). Na arena, `Played()` e conclusão da GPU só encerram
  usos já feitos. Se a arena reciclar a fatia nesse ponto, o próximo draw ainda pode religar um keep que aponta
  para bytes reaproveitados. Fecha com posse da fatia pelo keep ou revogação em toda reciclagem antes de aceitar
  outro bind, além da proteção dos pacotes já aceitos. Testar pressão de arena com keep de intervalo longo.
- **[D] Ganho.** O banco nativo já tem palavras no motor e caminho próprio; para o UBO pequeno lido da memória
  do jogo o staging é a fonte imutável existente. O UB0 separa esses grupos e o storage antes de atribuir os
  ~10% de `stage buffers` à cópia. UB1 deve medir a varredura que some, a manutenção do índice e a invalidação
  global por fence/compute. HD2 vale como limpeza localizada; o custo de copiar o estado plano ainda precisa
  aparecer no censo de entrega.

#### Deltas e diffs

- **P1-B1 fechado.** O caminho que pula a espera recusa acima de 64 B; o `verify` do payload preserva a ordem do
  controle e compara antes da publicação. Zero só vale com comparações acima de zero. Conferir a câmera do
  Ocarina e quantas esperas a faixa maior devolve, como previsto no Windows.
- **P2-B1 fechado no diff.** Conferidos o padrão, o `off` explícito e o aviso de modo inativo com render desligada.
  Confirmação das linhas reais e A/B de oclusão ainda devidos.
- **B2-B1 fechado no B2a.** `1421d978` preserva a rota antiga; `ece8a799` usa origem e destino verificados em
  `staged` e `on` (`vk_rasterizer.cpp:6014,6023`). A ordem de 10.138 resolve o defeito com uma tradução aceita, sem
  custo de outra trava. O jogo precisa ter atividade de DMA para validar esse modo; a janela do FE em 10.136 não tinha.
- **N2.** Desvio conservador aceito. O 3D normal sem execução só alimenta o sink (`gpu_split.cpp:791`); macro,
  corrida e chamada podem levar trabalho adiado. Classificá-las como escritor pode encurtar menos o corte,
  principalmente com macro na frente. Conferir cortes realmente encurtados/comparados e cauda antes do padrão.
- **HD1.** Extração mecânica aprovada. Conferidas a ordem de semente/delta, movimentação de flags e as condições
  dos contadores com os tipos do Maxwell. O código de Vulkan ainda depende da compilação no Windows.

**Rodou:** leitura dos cinco desenhos com 10.142, dos cinco diffs/desvios e da integração. Três sondas de sequência
em modelo: submissão da fence com draw atrás, tick de cópia ainda aberto e reciclagem com keep vivo.
**Não rodou:** Vulkan, jogo nem A/B na nuvem; harnesses dos diffs já constam no registro.

### 10.147 Decisões sobre o parecer 10.146: sete [B] aceitos, e um contrato novo que dois deles pedem (planejador, 2026-11-30; sobre `78e457fa`)

Os sete procedem; nenhum foi contestado. Dois (FN1-B3 e HT-B1) têm a mesma raiz, que o desenho não tinha: **quem
submete, e em que fronteira, quando a render toca um pacote com pacotes mais novos já preparados.** Isso vira um
contrato próprio (SB, abaixo), e os dois pacotes esperam por ele em vez de ganhar remendo.

- **U4-B2, aceito.** A resposta "query ativa" só vale onde o índice é alimentado. **Delta:** o índice de reports
  ativos passa a ser alimentado sempre que `render_thread=on`, não só com o flush exato; onde não estiver, a
  consulta responde "ativa" (espera). Faixa acima de 64 palavras deixa de responder "ativa" por tamanho: pergunta
  por página, num bit "report ativo" do livro, posto e tirado pelo mesmo sítio que mexe no índice por palavra. Caso:
  report tocado com fence pendente, flush exato desligado. Contador: custo de alimentar com o flush exato desligado.
  Os [D] de U3/U4 entram como casos (report carregado ainda por postar; página dormente na virada do `u32`) e como
  ordem de leitura: imagem viva antes da posição.
- **FN1-B3, aceito: o FN1 encolhe.** A fence pode submeter na hora, e um draw mais novo já pode estar preparado no
  tick aberto. **Delta:** do FN1 fica só o que não submete: a decisão de **pular** `ReleaseFences(false)` (marca
  desligada e render em dia, 10.142) e a delimitação de dono do FN1-B2. `SignalSyncPoint` e `SignalReference`
  seguem alcançando, contados. Postar fence espera o SB.
- **IU1-B1, aceito.** A escrita na memória do jogo e a atualização do cache usam **a mesma faixa de dispositivo
  verificada**: a escrita passa a ser pelo endereço de dispositivo traduzido uma vez (a segunda regra de 10.135, de
  novo), ou o upload é recusado para o caminho de hoje antes de gravar. A pergunta de query é a de U4-B2; sem índice
  alimentado, recusa. Mutante: gravar pelo endereço virtual depois de verificar o de dispositivo.
- **DC3-B4, aceito.** As páginas das tabelas de TIC e TSC de compute entram nas marcas de pool no post, pelo mesmo
  `pools.Note` do 3D, com os endereços e limites de `ComputeTables`. Casos: TIC e TSC trocados com a render atrás.
  A primeira imagem de leitura ainda não registrada fica como resto declarado, com contador próprio.
- **BW-B1, aceito: `quiet` estava definido pelo critério errado.** "CPU e Untracked" não basta: a página pode ter um
  keep de uniforme vivo, e hoje `OnCPUWrite` o invalida antes de perguntar pelo buffer. **Delta:** página com keep
  vivo nunca fica `quiet`; publicar um keep revoga o estado da página, no mesmo sítio. Com o UB1 isso é a consulta
  composta do livro (dono "buffers" quieto **e** nenhum dono "keep"); antes dele, o BW não liga `quiet` e só o
  `clean` vale. O reteste depois do store, em página de lista, mantém o par de RMW de hoje (`fetch_or` dos dois
  lados), não vira leitura simples. Caso: página suja, protegida por texturas, com keep. **Retirada:** a lacuna de
  10.143 sobre `listed` em `acq_rel`: é a decisão de 10.86 e 10.87; 10.74 descreve a versão anterior.
  - *[D] gargalo, adotado como regra de parada:* BW2 mede no mesmo braço o tempo dos núcleos, a dobra, a tomada
    vazia, a ocupação da trás e a cauda. Se o quadro não mover de novo, o BW3 **fica desenhado e desligado**, e
    antes de outro modo de escrita audita-se a espera da frente e da render. A fundação de donos segue.
- **HT-B1, aceito.** A render pode chegar ao draw com o tick da cópia ainda aberto, e é ela quem falta submeter.
  **Delta:** HT3 espera o SB; a fatia da cópia é presa na captura e solta na leitura. HT1 e HT2 seguem, contando
  produtor sem cópia e faixa coberta em parte.
- **UB2-B1, aceito.** A fatia é **do keep** enquanto o keep vive: a arena só recicla depois de revogar o keep, além
  de esperar os pacotes que a citam. Caso: pressão de arena com keep de intervalo longo.

#### SB, o contrato que falta: submissão por posição

Hoje a regra é implícita: a render só submete quando nada mais novo foi postado e a trás não está preparando
(o portão de preparo e a checagem de pacotes mais novos). Fence e leitura de cópia querem submeter **no meio** da
fila. O contrato a desenhar, em seção própria e antes de qualquer código:
- cada pacote diz até que tick o trabalho dele vai (o tick que a trás carimbou no preparo);
- uma submissão pedida pelo pacote *p* fecha o tick de *p* e abre outro para os pacotes mais novos, sem mover os
  ticks que eles já carimbaram;
- os lotes de download (`CommitAsyncFlushes`) têm a mesma fronteira: o que a metade de buffers de um pacote mais
  novo marcou não entra no lote da fence de *p*;
- a vida dos recursos carimbados segue o tick do pacote, como hoje.
É classe contrato e fundação (`AGENTS.md` 4.2): habilita FN1 (postar), HT3 e o DC4; julga-se por eles.

**Para o codador:** FN1 só na forma encolhida; DC1, DC2, U1 a U3, U5, HT1, HT2, UB0, UB1 e HD2 como o parecer
liberou. **Fila do planejador:** SB; depois os deltas de U4 e DC3 em texto de pacote; o item 6 de 10.139.

### 10.148 Relato: lacuna do F1 em `coalesced_signal_wait=none`, achada pelo contador de dono do FN1 (codador, supervisão; 2026-12-01)

Achado pelo codador do FN1 (verificado por ele no código, não relido inteiro pelo supervisor):
- Com `coalesced_signal_wait=none` e fence não atrasado, `RasterizerVulkan::ReachRenderForCoalescedSignal` pula o
  alcance também no invólucro `SignalFenceCoalescedDeferred`. `FenceManager::SignalFenceCoalescedDeferred` então anexa
  a `uncommitted_operations` na trás com a render possivelmente atrás.
- Pela regra escrita no F1-B1 (10.135) e pela delimitação do FN1-B2 (10.142), esse campo é da render ou de quem a tem
  parada.
- **Efeito:** com `none`, o contador "tem de dar 0" do FN1 (`fence manager entered outside its owner`) vai contar
  essa entrada. A corrida na lista é real (hipótese); fica escondida porque o padrão é `catchup`.
- **Decisão pendente (planejador):** uma de três:
  - o invólucro `Deferred` sempre alcança a render;
  - o `Deferred` sai do primeiro grupo do dono, com outra garantia para a lista;
  - aceitar o contador acima de 0 com `none`.

  Até lá, não usar `coalesced_signal_wait=none` como padrão. O commit de padrão do F1 já espera o `verify`.

**Estado:** `aberto`; com o planejador.

### 10.149 Relato: U5 parou em lacuna de contrato (codador, supervisão; 2026-12-01, sobre `22e39a14`)

Nenhum commit. O codador parou antes do código (verificado por ele; o supervisor conferiu o `grep`):
- **`AnyOwner` não existe** (`grep` em `src/` e `tools/`: 0) e 10.140 só dá a forma `AnyOwner(máscara, faixa)`. Faltam
  o tipo da máscara, os donos incluídos e a resposta para faixa fora do espaço. O espelho tem três mapas: `allowed`,
  `held` e `listed`.
- **As leituras de hoje não são intercambiáveis:**
  - o espelho responde por **todas** as páginas (`AllHeld`; bit limpo não afirma nada);
  - "a GPU já escreveu" responde por **alguma** (`Any`/`Test`);
  - `Any` dá verdadeiro fora do espaço, e `Test` dá falso;
  - a releitura do LW-B1 exige `AnySynchronized` (acq_rel), em par com o `Mark` de `ListPages`. Uma consulta única
    relaxada quebraria o par.
- **"A resposta composta" não está definida:** hoje há duas, `AnswerHeld` e `CompleteHeldAnswers`. Também não se diz
  quem guarda os mapas. Mover os mapas para o livro muda o dono no `WordManager` e no `MemoryTrackerBase`.
- **Custo nos sítios por entrada** (`puller.cpp`, `ClassifyEntry`) sem orçamento dito.

**Estado:** `bloqueado`; U5 volta ao planejador, para fechar a assinatura e a semântica de `AnyOwner`, a resposta
que fica no espelho e o dono dos mapas. Lista dos leitores de hoje: relato do codador. Os principais:
`SessionGpuWrittenPages` em `vk_rasterizer.cpp`, `vk_graphics_pipeline.cpp`, `maxwell_3d.cpp`, `puller.cpp`,
`kepler_compute.cpp`, `buffer_cache_base.h` e `dma_pusher.cpp`; o espelho em `HeldWriteMirrorCovers` e
`CompleteGuestCpuWrite`.

### 10.150 Relato: U3 entregou a peça pura e parou em lacuna de contrato (codador, supervisão; 2026-12-01)

**Entrou** `937aeda9` (cherry-pick de `d59ef040`): o bit de imagem viva no livro (`LiveImagePages`), criado e largado junto
com a posição pendente, e a decisão pura `LiveImage::ForEachUncoveredRun` / `Retire`. Testado com vistas vizinhas,
imagem esparsa e a mesma página em dois baldes; 6 mutantes mortos. Ninguém liga nem lê o bit ainda.

**Parou antes do cache de texturas** (verificado pelo codador):
- O desligar grava `PostedPublished() + 1` (10.142, U3-B1), mas o cache de texturas não alcança esse número: só
  inclui `render_pages.h`, e `Detail::render_of` é um `const void*`. Ligar uma fonte ao livro pede arquivo fora da
  lista: uma linha em `vk_rasterizer.cpp`, junto do `CreateRenderMarks`, ou um gancho em `session_lifecycle.h`.
- Quem desliga vai além do desenho. Além da render (e da trás quando empresta), um núcleo da CPU desliga por
  `UnmapMemory` → `UnregisterImage`, sob `texture_cache.mutex` e depois do alcance, e a thread de controle no
  desligamento também. A fonte tem de ser legível de qualquer thread e viver enquanto o cache viver.
- **Perguntas ao planejador:**
  - a fonte é um ponteiro para o número publicado, entregue pelo rasterizador ao livro, ou um gancho de sessão?
  - o núcleo da CPU é escritor legítimo do bit?

**Anotado pelo codador para o resto do U3:**
- O `grep` de 10.140 não acha troca de endereço sem `UnregisterImage`: os endereços só são escritos no construtor de
  `ImageBase`.
- `UnmapGPUMemory` só marca `Remapped`; o bit fica até a imagem sair, o que é o lado de esperar.
- A esparsa desliga pelos segmentos gravados no registro (`sparse_views`).
- Em `JoinImages`, a imagem nova liga antes do laço de sobreposições.
- `texture_cache.h` hoje é LF: a nota de CRLF de 10.140 e do `AGENTS.md` 3 está velha para esse arquivo.

**Estado:** `bloqueado` nos commits 2 e 3 do U3; com o planejador.

### 10.151 Decisões sobre os relatos 10.148 a 10.150 (planejador, 2026-12-01; sobre `88e349c3`)

- **10.148, F1 em `none`: opção 1.** O invólucro `SignalFenceCoalescedDeferred` sempre alcança a render, em qualquer
  modo de `coalesced_signal_wait`. É o que a regra escrita do F1-B1 (10.135) já dizia: `uncommitted_operations` é da
  render ou de quem a tem parada; o pulo do F1 vale só para `SignalFenceCoalesced`, que roda a operação na hora. O
  defeito é de implementação do desenho, não de contrato. Contador: quantas vezes o `Deferred` achou a render atrás
  com `none` (o que um carregamento da operação no pacote seguinte economizaria; só vira consumidor se o número
  pedir). Caso: `none`, render atrás, `Deferred` alcança. Mutante: pular o alcance no `Deferred`. O contador de dono
  do FN1 tem de dar 0 com `none` depois disto; é o teste de aceitação.
- **10.149, U5: o `AnyOwner` genérico é retirado.** O codador tem razão: as leituras de hoje têm semânticas
  diferentes de propósito (todas as páginas contra alguma; fora do espaço verdadeiro contra falso; o par de RMW
  `acq_rel` do LW-B1 contra leitura relaxada), e uma consulta única apagaria isso. O que o U5 queria de organização já
  está entregue pelo U1: um dono, uma criação, uma limpeza. **Decisão:** cada mapa fica com as consultas que tem, com
  o nome e a ordem de memória de hoje; consulta composta nasce no consumidor que a pede, escrita com as três
  propriedades (todas ou alguma; fora do espaço; ordem de memória). A primeira é a do BW (10.147, BW-B1: dono
  "buffers" quieto e nenhum keep). **Retirada:** o `AnyOwner(máscara, faixa)` de 10.140 e o pacote U5. Não é descarte
  por falta de ganho: a forma genérica era arquitetura pior.
- **10.150, U3: as duas perguntas.**
  1. **A fonte é do livro, entregue pelo rasterizador.** No mesmo ponto em que hoje arma as marcas
     (`CreateRenderMarks`), o rasterizador entrega ao livro um ponteiro para o contador publicado da render; o livro
     o guarda num átomo e expõe `RetirePosition()`, que devolve `PostedPublished() + 1`, ou 0 sem fonte (render
     desligada: não há pacote postado a cobrir). O rasterizador limpa o ponteiro antes de destruir a thread da render,
     e o `Reset` do livro também. Legível de qualquer thread; o cache de texturas só inclui o livro. A linha em
     `vk_rasterizer.cpp` entra na lista de arquivos do U3.
  2. **Sim, o núcleo da CPU é escritor legítimo.** O escritor do bit de imagem viva é **quem segura
     `texture_cache.mutex`**, como o do espelho é quem segura `buffer_cache.mutex`: a render, a trás quando
     empresta, o núcleo no `UnmapMemory` e a thread de controle no desligamento. A posição é máximo em série atômico e
     aceita qualquer thread. O núcleo desliga depois de alcançar a render, então a posição que grava só fica mais
     estrita.
  - **Retirada:** a nota de CRLF de `texture_cache.h` em 10.140 e 10.141. O arquivo está em LF desde `5a750500`
    (verificado: nenhum `\r` em `src/video_core`). A mesma nota está no `AGENTS.md` 3; fica com o usuário.
  - Os achados do codador (endereço só no construtor de `ImageBase`; `UnmapGPUMemory` só marca `Remapped`; esparsa
    pelos segmentos de `sparse_views`; `JoinImages` liga antes do laço) entram como casos do commit 2 do U3.

**Para o codador:** o resto do U3 (commits 2 e 3) e a correção do F1 podem ir. U5 sai da caixa.

### 10.152 Contrato SB: lote de downloads e submissão por posição (planejador, 2026-12-01; sobre `88e349c3`)

Pedido por FN1-B3 e HT-B1 (10.146, aceitos em 10.147). Classe contrato e fundação (`AGENTS.md` 4.2): habilita
postar fence, o HT3 e as cópias do DC4; julga-se por eles, não pelo quadro.

**O que já está seguro hoje, e por quê** (verificado em `render_thread.h`). A render já submete no meio da fila:
o `Finish` do contador de amostras em `PrepareCounter`, o flush do ASTC. Isso é seguro para os **ticks** por causa do
`CappedTicks`: a trás carimba staging e buffers com o tick aberto enquanto prepara, e um tick carimbado só conta
como completo para uma thread com teto quando um teto publicado acima dele completou, e teto só se publica num
momento em dia (render tocou tudo, trás sem preparar). A submissão periódica é segurada com pacote mais novo
(`MaybeSubmitAfterPlay`) e o portão (`SubmitGate`) protege a publicação do teto. **SB não mexe nisso.**

**O que não está seguro, e é a raiz dos dois [B]** (verificado em `buffer_cache_base.h` `QueueDownload` e
`buffer_cache.h` `CommitAsyncFlushesHigh`): a metade de buffers da trás, ao ligar um storage escrito, põe a faixa no
**lote de downloads** (`uncommitted_gpu_modified_ranges`, e `early_pending` com `trap-early`) na hora, antes de a
render gravar o comando que a escreve. Uma fence feita pela render no pacote *p* comete esse lote: grava a cópia de
saídas de pacotes *q* > *p* cujo comando ainda não existe, a fence sinaliza, e o pouso escreve na memória do jogo
bytes velhos e limpa a marca. O código já sabe disso: o alarme "tem de dar 0" do dreno de amostras dentro de pacote
postado (`vk_query_cache.cpp`, `Drain`) existe por esse motivo. Hoje nenhuma fence comete com pacote mais novo na
fila porque toda fence alcança a render.

**O contrato:**
1. **Lote por posição.** Toda adição ao lote feita pela trás **enquanto prepara o pacote postado *q*** vai para o
   lote pendente de *q*, não para o do cache. A render, ao terminar a gravação de *q* (o ponto em que hoje chama
   `RenderCap::Played::Done`), funde o lote de *q* no do cache. Fora do preparo (trás em dia, corpo emprestado,
   render tocando), a adição vai direto, como hoje. Lotes: downloads da fence; `early_pending`.
2. **Subtração em ordem de tempo real, com uma exceção.** Uma subtração feita pela trás ou por um núcleo do jogo
   (sob a trava) acontece depois, em tempo real, de toda adição pendente; ela tira do lote do cache, dos cometidos e
   **de todos os pendentes**. Uma subtração feita pela render tocando *r* (ou pela thread de fences, que entrega
   fences ≤ *r*) tira só do lote do cache e dos cometidos: os pendentes são de pacotes que a GPU roda depois.
3. **Cometer no pacote *p* vale.** Com 1 e 2, o lote do cache na render em *p* tem exatamente as saídas de pacotes
   ≤ *p*. Cometer dentro de *p* **antes** do `Done` vê ≤ *p* − 1, o que também é correto.
4. **Submissão no pacote.** `SubmitInPacket(motivo)`: a render submete (`Flush`, nunca `Finish`) dentro de um pacote
   com pacotes mais novos na fila. Não publica teto (só `MayPublish` publica), contada por motivo. É o que o `Finish`
   do contador já faz sem nome; ganha nome, contador e casos.
5. **Tick de gravação contra tick carimbado.** Um registro feito **pela render** (uma cópia atrás do produtor no
   segmento *depois* do dispatch, por exemplo) guarda o tick em que foi gravado, lido por ela na hora; é exato. Quem
   espera por ele na própria render submete antes se o tick está aberto (4) e espera o dispositivo direto, sem o
   teto. Um carimbo da trás continua passando pelo teto. Os dois tipos não se misturam: o registro diz qual é.

**O que fica por conta de cada consumidor** (não entra no SB):
- *Fence postada:* a render não chama nada da trás (`CatchUpRender`, `FlushCommands` com alcance) e não aplica as
  escritas seguradas do jogo (`InvalidateGPUCache` aplicaria na posição *p* escritas que a trás já leu para *q*);
  isso fica com a trás, no post, em ordem.
- *HT3:* a cópia da tabela guarda o tick de gravação (5); a fatia é presa na captura e solta na leitura.

**Pacotes:**
- **SB1, censo** (experimento de `AGENTS.md` 4.1, `EDEN_LOT_CENSUS=1`, uma linha por janela; nenhum comportamento
  muda). Por lote, quantas adições e subtrações por thread e por situação (trás preparando, trás em dia, núcleo,
  render, thread de fences); cometimentos na render com pacote mais novo na fila (tem de dar 0 hoje); submissões da
  render dentro de pacote, por sítio. Enumera os chamadores reais de `ClearDownload` e diz se o lote da cache de
  queries recebe algo da trás (o Q1 escreve payload na trás); é o que fecha a lista do SB2.
- **SB2, o lote por posição** (fundação, política `download_lots` = `direct` | `positional`, padrão `direct`). Uma
  estrutura pura num header testado: um anel de lotes pendentes indexado pelo número do pacote (o anel de pacotes tem
  64 vagas), adicionar, fundir, subtrair pelas duas regras. Em `positional` nada muda para o jogo, porque toda fence
  ainda alcança: a fusão acontece antes. O que se mede é a grandeza direta (custo de adicionar e fundir) e o
  contador "lote pendente ≤ `Played()` não fundido num cometimento" (tem de dar 0). Casos: adicionar em *q* e
  subtrair pela trás depois (some); subtrair pela render em *r* < *q* (fica); fundir na ordem; virada do anel;
  cometer antes do `Done`. Mutantes: subtrair da render nos pendentes; não subtrair da trás nos pendentes; fundir
  antes do `Done`; adicionar direto durante o preparo.
- **SB3, a submissão no pacote e o tick de gravação.** `SubmitInPacket` com contador; o `Finish` do contador passa a
  usá-lo para a submissão (a espera continua); o tipo do registro de tick (gravação ou carimbo) com a regra de espera
  de cada um. Casos: espera de tick de gravação aberto na render (submete, não trava); carimbo pelo teto.
- **Depois do SB, cada um em pacote próprio:** fence postada (FN1, a parte de postar), HT3, as cópias do DC4.

**Lacunas declaradas:** não li `TryReleasePendingFences`/`PopAsyncFlushes` além do que está em 10.141 nem
`InnerFence::Queue`; a regra 2 para a thread de fences é dedução e o SB1 confere; não sei se o lote da cache de
queries tem adições da trás.

**Estado:** `em desenho`. SB1 pode ir ao codador; SB2 e SB3 esperam o parecer.

### 10.153 U4, DC3, IU1 e UB2 em texto de pacote, com os deltas de 10.142 e 10.147 (planejador, 2026-12-01; sobre `88e349c3`)

#### U4, os consumidores das marcas (política `render_marks` = `sticky` | `ledger` | `verify`)

- **Antes, a lacuna do U2** (anotada pelo codador): quando o memo pula a marcação, a posição também não sobe.
  - *Alvo de render, memo acertando:* a imagem já existe na render, e a imagem viva cobre. O que falta é a imagem que
    sai entre dois draws: **o memo de alvos ganha a época de retirada na chave**. Retirar imagem sobe uma época
    atômica do livro antes de gravar a posição e desligar o bit; a trás, com época diferente, erra o memo e marca de
    novo. A corrida entre a consulta do memo e a retirada fica coberta pela regra de U3-B1: um pacote em preparo
    nesse instante tem número ≤ `PostedPublished() + 1`.
  - *Pool guardado:* o pool é lido pela render em todo draw, e não é imagem. **Cada pool guardado (`pools.Note`)
    guarda as faixas de dispositivo que marcou e o último pacote que o usou** (uma escrita por post; a trás é a única
    que escreve e lê). A posição de uma faixa é o máximo entre a das páginas e a dos pools guardados que a tocam.
- **Os quatro consumidores:**
  - `ProbeStreamWrite` (trás): imagem viva na faixa → espera tudo postado, como hoje. Senão, *p* = posição pendente
    (páginas e pools guardados); *p* > `Played()` → espera até `min(p, Posted())`. Query: posição **ou** report ativo
    na página (abaixo). Sem nada → corre adiante e carimba.
  - `MacroQueryReadIsStale`: as mesmas entradas.
  - `DecideExactFlush`: no ramo de texturas, marcação incerta, imagem viva ou posição pendente; os ramos de query
    (índice por palavra, query ativa) e de buffers ficam como estão. Posição de pool não substitui o índice por
    palavra.
  - A decisão do B2 já pergunta a `ProbeStreamWrite`.
- **U4-B2 (10.147):** o índice de reports ativos é alimentado sempre que `render_thread=on`; o livro ganha o bit
  "report ativo" por página, posto e tirado onde o índice por palavra é mexido. Consulta sem índice alimentado
  responde "ativo".
- **Ordem de leitura:** imagem viva antes da posição (aquisição); quem retira grava a posição antes de desligar o
  bit (liberação).
- **`verify`:** decide pelas marcas grudentas e compara; livro "espera" onde a marca diz "livre" é `disagree`. A
  render confere a cobertura ao ler pool, rodar report ou registrar imagem (`uncovered`). `shadow_read_ahead`
  (10.142). Os três têm de dar 0; o padrão troca com eles em 0 nos quatro jogos.
- **Casos:** retirada com pacote em preparo; memo de alvo acertando depois de retirada; pool guardado com escrita de
  stream depois de tocado o pacote que o marcou; report tocado com fence pendente e flush exato desligado; report
  carregado ainda não postado; página dormente na virada; faixa acima de 64 palavras. **Mutantes:** esperar sem o
  `min`; gravar a posição sem o `+ 1`; época fora da chave do memo; pool guardado sem último uso; ler a posição antes
  da imagem viva; consulta de query sem o bit de report ativo.
- **Contadores:** esperas inteiras contra limitadas; custo de marcar por post; alimentação do índice com o flush
  exato desligado.

#### DC3, o dispatch postado (política `posted_dispatch` = `off` | `on`; exige `compute_sides=split`)

Como em 10.141, com:
- **DC3-B4:** as páginas das tabelas de TIC e TSC de compute entram nos pools guardados no post (o mesmo `pools.Note`
  do 3D, com endereço e limite de `ComputeTables`), com o último uso do U4.
- **DC3-B1:** regra escrita (todo leitor de faixa de buffer decide pelas marcas postas no post); dispatch com storage
  escrito publica a marca de escrita do convidado (`PublishGuestWriteMark`); com o U4, as faixas escritas sobem a
  posição.
- **DC3-B2:** os dois segmentos dentro do mesmo portão e do mesmo `SetDeferRetireWaits` da metade do draw.
- **DC3-B3:** recusa por download adiantado pendente depois da metade de buffers deste dispatch, não pela política.
- **Recusas, contadas por motivo:** buffers de texel; indireto; storage escrito sobre página de lista; download
  adiantado pendente; TIC de imagem escrita ilegível; pipeline não construído; fence `Accurate`; diagnóstico; vista
  sem semente.
- **Casos:** TIC e TSC trocados com a render atrás; buffer apagado entre post e toque; storage escrito lido pelo
  flush exato antes de tocar. **Mutantes:** os de 10.141 mais tabelas de compute fora dos pools guardados.
- **Medir** (o [D] de 10.146): tempo das duas threads, espera por vaga e por descritor, submissões e cauda.

#### IU1, upload inline como operação de buffer postada

Como em 10.141, com **IU1-B1:** traduz uma vez; a escrita na memória do jogo e a atualização do cache usam a mesma
faixa de dispositivo verificada (escrita por endereço de dispositivo), ou recusa antes de gravar. A pergunta de
query é a do U4 (posição ou report ativo); sem índice alimentado, recusa. Depende do U4. **Mutante:** gravar pelo
endereço virtual depois de verificar o de dispositivo. **Medir:** no Ocarina, quantos dos 460 a 1.200 alcances/s de
upload somem e quanto sobra por motivo.

#### UB2, fatias de uniforme com vida por posição

Como em 10.145, com **UB2-B1:** a fatia é do keep enquanto ele vive. A arena só recicla uma fatia depois de revogar
o keep que a cita e de `Played()` passar o último pacote que a usou e o tick dele completar. Teto de bytes; estourou,
volta à cópia (nunca espera). Depende do UB0 (taxa de keep morto por tick) e do UB1 (no `dev`). **Casos:** pressão de
arena com keep de intervalo longo; keep religado depois do último uso postado. **Mutantes:** reciclar sem revogar o
keep; reciclar antes do tick completar.

**Para o codador, nesta ordem:** U4 (depois do U3 inteiro); DC3; IU1 (depois do U4). UB2 espera a rodada do UB0.

### 10.154 Leitura da rodada `bc82e3d7` por sítio: onde a trás ainda espera a render, e a ordem que isso dá (planejador, 2026-12-01)

Fonte: as linhas `Render thread`, `Back thread waits` e `Back thread tables and ranges` das 13 partidas de 10.136 no
branch `logs` (`bc82e3d7`, uma janela por partida; medido, uma partida por braço). O testador leu quadro e cauda; esta
leitura é a repartição das esperas, que 10.136 não trouxe.

| Espera da trás pela render (ms/s) | FE, padrão (2 partidas) | FE, `cpu_write_texture_notice=map` (2) | Ocarina (5 braços) |
| --- | --- | --- | --- |
| draw emprestado (alcance + parada no corpo) | 13 a 15 + 21 a 22 | 3 a 7 + 29 a 59 | 0 a 0,4 + 0,2 a 1,1 |
| vaga de draw (anel cheio, 63 a 64 de 64) | 20,5 a 20,9 | 7,2 a 7,6 | 0,9 a 4,1 |
| blit ou cópia (~330/s no FE) | 25,3 a 26,7 | 14,5 a 18,0 | 1,6 a 3,6 |
| `wait for idle` (recusado por `guest sync` 316 a 1.491/s) | — | — | 19,4 a 30,1 |
| query | 0,5 | 0,4 a 0,5 | 3,8 (Q1 `fence`) a 34,2 |
| flush de memória | 0 | 0 | 13 a 82 |

**O que isso diz:**
1. **No FE a maior espera tem uma causa só: o draw emprestado pela tabela de handles.** São 26 a 28 empréstimos por
   segundo; a tabela vem de compute (`1 draws since the last compute dispatch`, bytes iguais em 100%); `Finish` 29/s,
   19 ms/s, 15 dentro da trava do draw. A render parada no `Finish` deixa o anel encher, e a trás paga em três sítios:
   alcance, parada no corpo e vaga de draw, ~55 ms/s somados. Com o T2 (`map`) a vaga cai de ~20 para ~7 ms/s (a render
   deixa de esperar núcleos na trava de texturas), e o tempo vai para a parada no corpo: a soma não cai. **Hipótese**
   com uma partida por braço: é a dissociação que o revisor apontou para o BW (10.146), vista aqui no T2.
   **Consequência:** o HT3 (10.144) é o item de maior espera da trás no FE, e ele espera o SB (10.152). **SB2, SB3 e
   HT3 passam à frente de U4, DC3 e IU1 na fila do codador**, assim que o parecer de 10.152 sair.
2. **Blit no FE, 15 a 27 ms/s:** o B1 (`posted_blit`) está no `dev` desde 10.129 e nunca rodou. É a segunda espera do
   FE, e a rodada que falta é dele.
3. **No Ocarina, `wait for idle`, 19 a 30 ms/s, recusado só por `guest sync`:** é exatamente o que o W1
   (`wfi_guest_sync`) trata, também nunca rodado.
4. **Query no Ocarina:** o Q1 em `fence` já levou de 34 para 3,8 ms/s nesta rodada (uma partida). Falta o par isolado
   de 10.138.
5. **Flush de memória no Ocarina, 13 a 82 ms/s:** variância grande entre braços com cenas de carga diferente
   (draws postados de 25 a 87 mil/s). A rodada não traz os motivos por sítio; é o censo E2 que os dá.

**O item 6 de 10.139 fica sem desenho por enquanto, com motivo:** os sítios que restam (blit sem escala, DMA de
imagem, recusas de `wait for idle`) já têm consumidor no `dev` sem rodada (B1, W1) ou dependem do censo E2. Desenhar
antes repetiria o erro de 10.142: formato que muda depois da primeira leitura. Volta quando chegar B1, W1 ou E2.

**Pedido ao usuário, em ordem** (todos já estão em `windows-pending.md`; esta é a prioridade, posta no topo dela):
B1 (FE), W1 (Ocarina), HT2 `verify` (FE, pré-requisito do HT3), E2 com P3 na mesma partida (as duas chaves são
contadores).

### 10.155 Relato do testador: o FE trava no carregamento em `dfacc9d5`; B1, W1, censos E2 e P3 e DC1 no Ocarina (2026-12-01)
- **Estado:** medido, pela prioridade de 10.154. Logs `be1265d`. Build `Release` do `dev` em `dfacc9d5`, `medio`, `render_thread=on` (padrão). Ocarina embaixo da sacada, 60 s parado, janela do `quit` −61 ao −1, uma partida por braço.
- **FE: não chega ao jogo, também no padrão** (ordem 1 de `AGENTS.md` 1). Rota `fe-35-60fps.json`, com o mod `60 FPS`.
  - **Partidas:** a 1ª, `posted_blit=verify` (`064352`), e uma sem chave (`064456`).
  - **Sintoma:** congelam no carregamento depois do A do título. 0 FPS, presents parados (282 e 55), mais nada no log depois de ~42 s, salvo `[ThreadBudget] threads: no frames`. O processo continua gastando CPU (15,8 e 11,0 s de CPU em 5 s).
  - **Pilha:** três dumps (dois do braço B1, um do padrão) dão a mesma pilha na `GPUBack`: `ListPageCopies::Table::NoteMutation` dentro de um `std::find`. A chamada vem de `NoteListPageBufferMutation` ← `SynchronizeAndMarkStorageBinding` ← `BindHostComputeStorageBuffers` ← `ComputePipeline::Configure`.
  - **Outras threads:** a `GPU` espera a trás em `GpuSplit::WaitForPosition` (de `ProcessSemaphoreTriggerMethod`), e a `GPURender` está ociosa no `Channel::Loop`.
  - **Hipótese, não verificada:** o `std::find` sobre `pending` em `NoteMutation` (`list_page_copies.h`, ramo `ProducerCopy`) cresce sem ninguém esvaziar a lista. Entrou com o HT1 (`81d332ba`, `05ab8555`), ligado com `gpu_written_lists` e sem política para desligar.
  - **O que ficou parado:** B1, W1, HT2 `verify`, E2 com P3, UB1 e DC1 no FE.
  - **Dumps e pilhas:** `tester\r2-01-fe-b1verify\hang*.dmp`, `hang*-stacks.txt` e `tester\r2-00-fe-default\` (só na máquina do usuário).
- **Imagem do Ocarina:** olhada nos prints; nada errado. `disagree`, `declined on the render thread` e `WFI target missing` deram 0 em todas as partidas.

| Braço (`EDEN_POLICY=` ou chave) | Quadro | `1% low` | `>40 ms/min` | Linha própria (relatório do meio da janela) |
| --- | --- | --- | --- | --- |
| `posted_blit=verify` | 30,8 ms | 24,7 | 12 | `Posted blit`: caught up 64/s; verify: compared 0/s, disagree 0/s |
| `posted_blit=on` | 30,2 ms | 24,9 | 8 | posted 0/s, caught up 66/s (pages not named 0/s), declined on R 0/s |
| `wfi_guest_sync=verify` | 31,3 ms | 21,4 | 12 | compared 1.366/s, not compared 0/s, values changed 0/s, disagree 0/s |
| `wfi_guest_sync=carry` (1, 2) | 30,2 / 30,4 ms | 25,1 / 24,2 | 6 / 8 | WFIs postados que carregaram valores 1.394 / 1.371/s, valores 3.223 / 3.170/s; `guest sync` 0/s |
| padrão (`refuse`) | 30,7 ms | 24,0 | 14 | `guest sync` ~1.390/s |
| `EDEN_CATCHUP_CENSUS=1 EDEN_LOCK_HOLD_CENSUS=1` | 30,6 ms | 25,1 | 5 | linhas `[CatchUpCensus] window` e `[LockHoldCensus] window` (abaixo) |
| `compute_sides=split` | 30,7 ms | 24,9 | 10 | split 4.362/s; DC3: would post 2.253/s; recusas (any / alone): indirect 378 / 95, list page 315 / 0, early download 2.014 / 1.700 por segundo |

- **W1, alcances da trás pela render (`E caught R up by entry`, média por relatório da janela):**
  - `wait for idle`: ~910/s no padrão, 926/s no `verify` e 0 nos dois `carry`.
  - `memory flush`: 1.700 a 1.950/s em todos os braços.
  - **Quadro:** `carry` 30,2 / 30,4 ms contra `refuse` 30,7 ms, uma partida de controle. Dentro do ruído de 30,2 a 31,3 ms desta rodada.
- **B1 no Ocarina:** nada postado. `compared 0` no `verify` e `posted 0` no `on`: as ~65 cópias de superfície por segundo só alcançam. O FE, onde estão os blits com escala, não rodou.
- **E2 (Ocarina), entradas por sítio por segundo:**
  - blit ou cópia 10.266 (upload inline 10.136, R atrás 145), signal fence 8.367, dispatch compute 6.040, memory flush 4.764, query 3.075, wait for idle 1.380.
  - `TryPost` recusado: query report 3.258, counter reset 496.
  - Surface copies `must_accelerate` 0.
- **P3 (Ocarina), µs/s segurando:**
  - `GetFlushArea.trap(buffer)` 29.010 (máximo 1.645 µs, 202 acima de 100 µs).
  - `OnCachedWrites(buffer)` 14.522 (máximo 979 µs, 124 acima de 100 µs).
  - `OnCPUWrite(buffer)` 13.199 (75.015 tomadas, máximo 118 µs).
  - O 10.125 pedia o P3 no FE, que não rodou.

### 10.156 Decisões sobre 10.155: o FE travado, a concorrência dos desenhos e a terceira regra (planejador, 2026-12-01; sobre `d4481d43`)

#### O FE travado (ordem 1 do `AGENTS.md` 1)

**Leitura do código** (verificado, `list_page_copies.h` `Table::NoteMutation`, `buffer_cache.h`
`NoteListPageBufferMutation` e `MarkWrittenBuffer`): toda escrita de storage de um dispatch é anotada página a página,
e cada página de produtor faz um `std::find` na lista `pending`. Desde o HT1 as páginas de tabela de handles também
entram nesse caminho (até 1.024 páginas). Um bind de storage nativo marca a janela inteira (8 MiB) como escrita, então
cada bind percorre todas as páginas registradas que a janela cobre, cada uma com uma busca linear na lista: custo
quadrático por bind, em ~6.000 dispatches por segundo. É coerente com a pilha (`std::find` em `NoteMutation`, a trás
gastando CPU sem avançar). **Hipótese:** o log travou antes da primeira janela de estatística, então o número de
páginas registradas não está medido.

**Decisão, localizada, antes de qualquer outra coisa da fila:**
1. O registro e as cópias do HT1 só rodam com `handle_table_read=verify`. Em `lend`, o padrão, o caminho é o de antes
   do HT1. Nada falha em silêncio: o log diz se o HT1 está ligado.
2. A pertença à lista `pending` passa a ser um campo da entrada (custo constante), em qualquer modo.
3. Contadores: páginas anotadas por dispatch para o leitor de tabela; cópias gravadas por segundo.
4. Caso: 1.024 páginas registradas e uma escrita sobre todas; a lista sai com cada página uma vez. Mutante: anotar a
   página duas vezes.
5. O testador repete o FE no padrão. **HT2 `verify` não roda no FE** até o item abaixo.

**Retirada parcial de 10.144, a cópia atrás do produtor para a tabela de handles.** O desenho supunha que o produtor
escreve a faixa da tabela. Com as janelas nativas, todo dispatch "escreve" todas as páginas registradas, e o HT1 grava
a cópia de todas depois de cada dispatch: trabalho na trás e na GPU por dispatch, quando o leitor aparece ~28 vezes por
segundo. **Forma nova:** a cópia é feita **pelo leitor**. O pacote do draw que lê a tabela leva "copiar estas páginas
primeiro"; a render grava a cópia em ordem (depois do produtor, que veio antes no fluxo), submete, espera o tick de
gravação dela sem trava nenhuma (10.152, regras 4 e 5) e lê. Cópias = leituras, não dispatches. Para o leitor de
lista o HT1 não muda nada.

**Retirada da conta de 10.154 para o HT3.** Os ~55 ms/s de espera da trás no FE não saem todos com o HT3: a render
continua parada esperando a GPU (~0,7 ms por leitura, porque o produtor vem um draw antes e a GPU ainda não o rodou),
e nesse tempo a trás enche o anel de 64 pacotes. O que o HT3 tira com certeza: o `Finish` com as duas travas na mão
(~15 ms/s que seguram núcleos e a trás) e a parada da trás no corpo emprestado. **Tirar a parada da render** pede que
a CPU não precise dos bytes: ou servir os bytes anteriores e conferir depois (`EDEN_SPECULATIVE_HANDLES=1`, já no
`dev`, bytes iguais em 100% nos logs, o braço C do testador que nunca rodou), ou a GPU resolver os handles. A partida
do braço C sobe na prioridade.

#### A concorrência dos desenhos (pedido do usuário)

Direção do usuário: cortar trabalho na trás e redistribuí-lo entre as threads depois; o que entra agora não pode
piorar travas, esperas ou sincronização. Conferi os desenhos de 10.140 a 10.153 e o que já entrou:

| Item | Trava nova | Espera nova | Trabalho que entra na trás | Situação |
| --- | --- | --- | --- | --- |
| U1 a U3 (livro, posição, imagem viva) | nenhuma; o bit de imagem viva é escrito sob a trava de texturas que já está tomada | nenhuma; a guarda passa a esperar só até a posição | um máximo atômico por página marcada no post | ok |
| U4 | nenhuma | encurta esperas (até a posição) | uma escrita por pool guardado por post | ok |
| FN1 encolhido | nenhuma | tira uma | nenhum | ok |
| DC1, DC2, DC3 | nenhuma; a render não toma a trava de buffers | nenhuma | tira o dispatch da trás (a metade de buffers fica) | ok |
| IU1, B2 | nenhuma | tira alcances | nenhum | ok |
| UB1 | nenhuma | nenhuma | tira a varredura de keeps | ok |
| **HT1** (entregue) | nenhuma | nenhuma | **anotação e cópia por página por dispatch** | **errado: travou o FE; desligado e redesenhado acima** |
| **SB2 como escrito em 10.152** | **a fusão do lote por pacote na render pediria a trava de buffers a cada pacote, contra a metade de buffers da trás** | — | — | **corrigido abaixo** |
| **BW (10.143)** | nenhuma | nenhuma | **a dobra roda em quem toma a trava de buffers, quase sempre a trás (~40 mil páginas por segundo no FE)** | **declarado; o BW3 só liga se a ocupação da trás não subir** |

**SB2, correção (sem fusão na render).** Não há fusão por pacote. O anel de lotes pendentes é guardado pela trava de
buffers, que a trás já segura na metade dela quando adiciona. Quem comete (a fence, sempre sob as travas que já toma)
pega, na hora, os lotes pendentes até a posição que está tocando. Nenhuma trava nova, nenhum trabalho por pacote na
render. As regras 2 e 3 de 10.152 valem iguais; a 1 muda de "a render funde" para "o cometimento pega até *p*".

**BW, regra de parada reforçada:** o BW2 mede a ocupação da trás com a dobra; se subir acima do orçamento de 3%, o BW3
fica desligado mesmo que os núcleos ganhem. Mover a dobra para outra thread é desenho a fazer, não hipótese a ligar.

#### A terceira regra para todo consumidor (junta-se às duas de 10.135)

3. **Cada pacote diz três coisas, com número ou "nenhum": as travas novas, as esperas novas e o trabalho que entra na
   trás.** Estrutura lida por outra thread tem um escritor só (ou ordem escrita) e é lida sem trava. Trabalho que
   entra na trás diz para onde vai depois. O revisor recusa pacote sem as três linhas.

#### Leitura do resto de 10.155 (Ocarina, uma partida por braço)

- **W1 `carry`:** `guest sync` 0, alcances de `wait for idle` de ~910/s para 0, `disagree` 0 com 1.366/s comparados,
  quadro no ruído da rodada. Falta o FE para virar candidato a padrão.
- **B1:** o Ocarina não tem cópia de superfície `must_accelerate` (0): o B1 não posta nada lá. Só o FE dirá.
- **Upload inline (E2):** 10.136 entradas por segundo, mas só 145 com a render atrás. **Retirada parcial de 10.141:**
  o IU1 tira pouca espera no Ocarina; a maior parte dos alcances já acha a render em dia.
- **DC1:** o DC3 postaria 2.253 dos 4.362 dispatches por segundo; a recusa por download adiantado (1.700/s sozinha)
  é a maior. O DC4 (a cópia adiantada no segmento *depois*) é o que abre o resto.
- **P3:** a leitura armada do jogo (`GetFlushArea.trap`) segura a trava de buffers 29 ms/s, máximo 1,6 ms;
  `OnCachedWrites` 14,5 ms/s; `OnCPUWrite` 13,2 ms/s em 75 mil tomadas. **A leitura do jogo é a maior dona da trava
  de buffers fora da trás e da render**, e é o próximo desenho de concorrência (item 6 de 10.139, que agora tem
  número).

**Para o codador:** o conserto do HT1 (itens 1 a 4 acima) **antes de tudo**. Depois, a fila de 10.154 com o SB2
corrigido aqui.

### 10.157 Relato do testador: o FE no conserto do HT1 (`6d02143f`): B1, W1, E2 e P3, UB1, DC1 e o braço C (2026-12-01)
- **Estado:** medido, a pedido do usuário. Logs `cd0d7f6` (o padrão, `072225`) e `bdb216f` (os 8 braços). Build `Release` em `6d02143f` (o conserto de 10.156), `medio`, mod `60 FPS`, FE na praça, 35 s parado, janela do `quit` −35 ao −6, uma partida por braço.
  - **Roteiro:** `tester\fe_arm.py` com a rota `fe-35-60fps.json`. Ele espera o título pelo print; a rota sozinha perdeu o título uma vez e o jogo entrou na apresentação.
  - **Controle:** a partida do padrão da mesma build, rodada 10 minutos antes (`072225`).
- **Fora:** HT2 `verify` (10.156 item 5: não roda no FE até o leitor copiar).
- **Imagem e contadores:** imagem certa nos prints da praça. `disagree`, `declined on the render thread`, `WFI target missing` e `failed on R` deram 0 em todas as partidas. Nenhum aviso `[SpeculativeHandles]` além da linha de início.
- **Ruído:** o quadro caiu em patamar no meio do lote. As três primeiras partidas com chave ficaram em 35,8 a 36,6 ms, e as cinco últimas em 33,3 a 35,1 ms, inclusive os dois censos, que não mudam comportamento. Como em 10.39, os quadros desta rodada não decidem nada abaixo de ~3 ms.

| Braço (`EDEN_POLICY=` ou chave) | Quadro | `1% low` | `>40 ms/min` | Linha própria (relatório do meio da janela) |
| --- | --- | --- | --- | --- |
| padrão (`072225`) | 36,8 ms | 16,5 | 308 | `Back thread waits: Finish` 26/s, 15,5 ms/s (todo na trava do draw); emprestados por `handle table GPU-modified` 26 a 27/s |
| `posted_blit=verify` | 35,8 ms | 17,6 | 259 | caught up 526/s; verify: compared 131/s, disagree 0/s |
| `posted_blit=on` | 36,3 ms | 17,1 | 300 | posted 130/s, caught up 391/s (pages not named 0/s), declined on R 0/s |
| `wfi_guest_sync=verify` | 36,6 ms | 17,3 | 292 | compared 127/s, not compared 0/s, values changed 0/s, disagree 0/s |
| `wfi_guest_sync=carry` | 33,9 ms | 18,8 | 147 | WFIs postados que carregaram valores 140/s, valores 1.079/s |
| `EDEN_CATCHUP_CENSUS=1 EDEN_LOCK_HOLD_CENSUS=1` | 33,8 ms | 18,3 | 145 | linhas `[CatchUpCensus] window` e `[LockHoldCensus] window` (abaixo) |
| `uniform_keep_index=verify` | 35,1 ms | 18,3 | 149 | escritas pedidas 396.122/s: sem keep nas páginas 372.988/s, keeps por página 23.134/s, varridas na dúvida 0/s; keeps encerrados 21.921/s; compared 1.589.150, disagree 0 |
| `compute_sides=split` | 33,3 ms | 18,9 | 126 | split 5.842/s; DC3: would post 3.876/s; recusa só `early download` 1.966/s (any = alone); o resto 0 |
| C: `EDEN_SPECULATIVE_HANDLES=1` | 33,6 ms | 18,5 | 265 | `Finish` 1,0/s, 0,5 ms/s (padrão: 26/s, 15,5 ms/s); emprestados por `handle table GPU-modified` 1/s (padrão 26 a 27/s) |

- **E2 (FE), entradas por sítio por segundo:**
  - signal fence 7.508, blit ou cópia 6.843 (upload inline 6.275, R atrás 13; surface copy 568, R atrás 342), dispatch compute 5.837, query 2.637, memory flush 1.084, wait for idle 142, lend draw 134.
  - `TryPost` recusado: query report 2.152, counter reset 370.
  - Surface copies `must_accelerate` 142/s (R atrás 82), nenhuma recusada pelo cache de texturas.
- **P3 (FE), µs/s segurando:**
  - `GetFlushArea.trap(buffer)` 45.426 (2.060 tomadas, máximo 16.779 µs, 93 acima de 100 µs).
  - `OnCPUWrite(buffer)` 31.080 (161.083 tomadas, máximo 202 µs).
  - `OnCPUWrite(texture)` 1.905 (122.454 tomadas).
- **Braço C:** a chave tira quase todo o `Finish` da trás no FE: 15,5 → 0,5 ms/s, e os empréstimos por tabela de 27 → 1/s.
  - **Quadro:** 33,6 contra 36,8 ms do controle (−3,2 ms). O controle foi rodado antes da queda de patamar, então a diferença é só uma indicação.
  - **Falta:** um par alternado padrão/C no mesmo lote.

### 10.158 Decisões sobre 10.157: a tabela especulativa vira desenho de promoção, e a trava de buffers segura por um núcleo até 24 ms (planejador, 2026-12-01; sobre `6753813b`)

**O conserto do HT1 vale:** o FE chega à praça no padrão, imagem certa, os contadores "tem de dar 0" em 0. O item
sai da caixa do codador.

#### 1. A trava de buffers nas mãos de um núcleo do jogo por 15 a 24 ms (o achado maior da rodada)

Fonte: as 16 janelas `[LockHoldCensus]` da partida com o censo (`073741`, logs `bdb216f`), medido, uma partida.

| Na praça (12 janelas de 4 s) | Por segundo | Tomada mais longa | Tomadas acima de 100 µs |
| --- | --- | --- | --- |
| `GetFlushArea.trap(buffer)` (a leitura armada do jogo) | ~2.000 tomadas, 30 a 92 ms segurando | 15,3 a 24,3 ms | 84 a 94 por janela |
| `OnCPUWrite(buffer)` | ~160 mil tomadas, 28 a 32 ms segurando | 95 a 232 µs | 0 a 6 por janela |

- **O trabalho dentro da tomada é pequeno** (verificado em `BufferCache::ReadTrapFlushArea`: pousar o que já chegou,
  `IsRegionGpuModified`, conjuntos de faixas; nenhuma espera no código). Os bytes pousados são 3,6 MiB/s. Na janela
  de carregamento, antes da praça, a tomada mais longa é de 3 µs.
- **Hipótese:** a thread do núcleo é tirada da CPU com a trava na mão. Os máximos se agrupam em 15,3 a 17,2 ms e logo
  acima, perto do quantum do Windows com o relógio padrão (15,6 ms). Com `gpu_thread_placement=pin`, frente, trás e
  render têm um núcleo físico cada, e os núcleos do jogo, o `HostTiming` e o resto dividem os outros.
- **Por que importa:** enquanto essa tomada dura, a metade de buffers da trás e o corpo emprestado da render não
  andam. Duas a três tomadas dessas por segundo bastam para explicar parte dos quadros acima de 40 ms do FE (145 a
  308 por minuto nesta rodada). Não demonstrado: é hipótese até o diagnóstico abaixo.
- **Diagnóstico primeiro** (`AGENTS.md` 8: a primeira divergência antes da hipótese). Experimento de 4.1:
  `EDEN_LOCK_HOLD_CENSUS=2` acrescenta, para cada tomada acima de 1 ms, o tempo de CPU da própria thread durante a
  tomada (`QueryThreadCycleTime` no Windows) e a repartição entre pousar, calcular a área e o resto. Uma linha por
  janela: tomadas longas, parede somada, ciclos somados, e quantas tiveram menos de 10% de CPU. A ferramenta declara a
  interferência: duas leituras de ciclos por tomada longa.
  - **Ciclos ≈ parede:** o trabalho está dentro; o que achar decide.
  - **Ciclos ≪ parede:** preempção com a trava na mão. Candidatos, medidos um a um: subir a prioridade da thread só
    enquanto ela segura uma trava das caches da GPU (escopo curto, contado); e tirar a leitura armada da trava de
    buffers, que precisa dela só para decidir a área, não para pousar. Os dois atacam o mesmo defeito de forma
    diferente e não se excluem.
- **`OnCPUWrite(buffer)`, ~31 ms/s em 160 mil tomadas:** confirma no FE o alvo do BW (10.143); a regra de parada dele
  fica como está.

#### 2. A tabela de handles especulativa (braço C): desenho de promoção

**Medido** (uma partida): `Finish` da trás de 15,5 para 0,5 ms/s; empréstimos por tabela de 27 para 1 por segundo;
imagem certa; nenhum aviso de mudança. Quadro 33,6 contra 36,8 ms, mas o controle rodou antes da queda de patamar:
indicação, não ganho medido. Pelo `AGENTS.md` 4.1, a promoção só entra em código com o ganho ≥ 1 ms num par alternado.
O desenho fica pronto agora.

**O que muda em relação ao experimento:** o experimento serve os bytes da memória do jogo por até 2 s sem conferir, e
confere com um download real com `Finish`. A promoção troca isso por conferência **em toda leitura servida, sem
esperar**:
- **Política** `handle_table_read` ganha o modo `speculate` (os modos ficam `lend`, `verify` e `speculate`; `lend`
  segue o exato selecionável). Relaxado e declarado: um draw pode usar handles velhos entre a mudança da tabela e a
  conferência dela, um a dois quadros.
- **Servir:** na trás, em `CaptureHandles`, uma faixa com sequência de downloads iguais (32, como hoje) é capturada
  da memória do jogo e o draw é postado. A sequência e as faixas passam a ser da sessão (hoje são do processo).
- **Conferir:** a mesma captura põe no pacote uma cópia da faixa para staging, como comando de buffer destacado (a trás
  já segura a trava de buffers ali para o teste de escrita da GPU). A render grava a cópia ao tocar e anota o tick de
  gravação. A comparação roda quando o tick já completou, na próxima consulta da mesma faixa, sem esperar. Bytes
  diferentes: `disagree` contado e registrado, sequência zerada, e a faixa volta a ser emprestada até refazer a
  sequência.
- **Some:** o download real a cada 2 s com `Finish` sob as travas.
- **Terceira regra:** trava nova, nenhuma; espera nova, nenhuma; trabalho na trás, uma cópia destacada por leitura
  servida (~27/s no FE) e a comparação de bytes (tabelas de poucos KB). A cópia sai da trás com o dispatch postado.
- **Testes e mutantes:** decisão pura de servir e conferir (sequência, `disagree` zera, faixa diferente não serve);
  mutantes: servir sem sequência; não zerar no `disagree`; comparar antes do tick.
- **Padrão:** troca com o par alternado mostrando ≥ 1 ms, imagem certa, e `disagree` 0 nas partidas do FE.
- **O HT3 (exato, a render espera sem trava) fica na fila, depois.** Com `speculate` no padrão, ele é a forma exata e
  sem travas do modo `lend`.

#### 3. O resto

- **W1 `carry` e B1 `on`:** `disagree` 0 nos dois jogos; no FE o B1 postou 130 blits/s e o W1 carregou 140 WFIs/s. São
  candidatos a padrão, mas a rodada teve queda de patamar no meio: falta um par alternado de cada.
- **DC1 no FE:** o DC3 postaria 3.876 dos 5.842 dispatches/s; a única recusa é o download adiantado (1.966/s). O DC4 é
  o que abre o resto também no FE.
- **UB1 `verify`:** `disagree` 0 em 1,59 milhão de comparações; ~94% das escritas pedidas não acham keep na página.

**Para o codador, nesta ordem:** o diagnóstico `EDEN_LOCK_HOLD_CENSUS=2` (experimento, ~20 linhas, só Windows, uma
linha por janela); depois a fila de 10.154 com 10.156. A promoção de `speculate` espera o par.


### 10.159 Parecer do conserto do HT1, do livro e dos pacotes de concorrência sobre `ab2eee48` (revisor, 2026-12-01)

**Veredito:** conserto do HT1, U1–U3, HD2, DC1/DC2 e UB1 `aprovados` no diff, com a pendência transversal
TEST-B1. HT2 mantém o embargo de rodar `verify` no FE. FN1 reduzido bloqueado em FN1-B4. O F1 em `none` continua
bloqueado até o diff de 10.151. Nos desenhos, SB2 e U4 voltam com deltas. SB3 pode andar separado, observado o
teto existente. IU1, DC3 e UB2 mantêm os pré-requisitos e a terceira regra abaixo.

#### HT1, regra de custo e novas medidas

- **HT1.** No `lend`, o registro retorna antes de inserir página; a contribuição do HT1 à busca e à cópia fica
  vazia. `NoteMutation` usa a pertença na entrada e `TakePending` limpa a marca dos itens que retirou
  (`buffer_cache.h:3765`, `list_page_copies.h:151–178`). A busca quadrática saiu da rota de listas também.
  Verificado no diff e na rodada 10.157: o FE chega à praça no padrão, imagem certa. O `verify` ainda pode
  copiar por dispatch em janelas grandes e fica fora da rodada do FE. HT2 confere só cópias completas e prontas;
  essa conferência continua útil em cargas cobertas, com contagem de comparadas acima de zero.
- **Terceira regra aprovada.** Travas, esperas e trabalho na Trás são parte do pacote, inclusive quando o trabalho
  acontece com a política no padrão. Para DC3, a tabela de 10.156 não cobre marcações de pools e storage,
  montagem dos dois segmentos, vagas e descritores; faltam as linhas no fechamento, com a ocupação da render e
  a cauda como contrapeso. IU1 deve dizer quanto custam a guarda, a tradução e o preparo por chamada admitida.
  UB2 deve declarar quem administra o teto da arena e o custo do rebind/retirada; com teto cheio mantém a cópia
  existente, sem espera. A tabela é suficiente onde explicita o custo e a prática confirma o caminho.
- **[D] Gargalo.** No Ocarina são 145 uploads/s achando a render atrás, de 10.136 entradas/s (10.156). Isso reduz
  o teto direto do IU1. No FE, o maior candidato a transferir trabalho é DC3 (3.876 de 5.842 dispatches/s no censo);
  a próxima fatia de cópia é o que abre os demais 1.966/s. Oportunidade diferente é a cauda: a mesma trava fica
  15–24 ms com um núcleo do jogo em algumas leituras, mesmo com o FE novamente jogável. Priorizar separar CPU de
  parede nesses eventos antes de acelerar as 160 mil tomadas curtas de escrita. W1 e B1 têm cobertura em jogo;
  o A/B ainda precisa de pares, dado o salto de patamar do FE da rodada.
- **[D] Censo de leitura.** `LOCK_HOLD_CENSUS=2` lê ciclos no início de toda tomada instrumentada e amostra
  a repartição mesmo nas curtas; a própria linha de log diz isso. Hipótese de preempção só se sustenta com amostra
  válida e ciclos muito abaixo da parede. Separar tomadas sem ciclos e comparar a distribuição com o modo 1
  antes de atribuir o tempo a preempção ou a uma fase do código. O censo de uniformes pode rodar como planejado.

#### Fences e SB (10.151, 10.152 e 10.156)

- **[B] FN1-B4, reincidência de FN1-B1.** `ReleaseFences(false)` amostra a marca pendente *antes* de ver se a
  render terminou (`vk_rasterizer.cpp:5674–5695`). Um report tocado nesse intervalo liga a marca e publica que
  terminou. A Trás junta «sem pendência» antigo com «render em dia» novo e pula a liberação; se já era hora de
  emitir a fence, o valor só chega numa próxima oportunidade. Fecha lendo a marca depois de observar a render em
  dia e ausência de carregados. Caso de integração: render começa atrás, liga a marca e termina entre as duas
  leituras. Reaproveitar a guarda de dono e manter a atualização de época de uniformes que já consta no skip.
- **F1 em `none`.** Confirmado o relato 10.148: o deferred chama a mesma decisão de alcançar do sinal imediato
  (`vk_rasterizer.cpp:5583–5635`), mas anexa à fila de operações (`fence_manager.h`, `SignalFenceCoalescedDeferred`).
  Aprovo a divisão proposta em 10.151: alcançar só no invólucro deferred, preservar o imediato. O diff ainda
  falta. A validação é o contador de dono em zero com `none`, com execução do caso e o custo dos alcances mantidos.
- **[B] SB2-B1.** Tirar a fusão da render é a direção certa, mas o anel de 64 de 10.152 era dimensionado para
  pacotes por tocar. Depois de 10.156, um lote de pacote já tocado vive até o próximo commit. O produtor reutiliza
  a vaga olhando `Played()` (`vk_rasterizer.cpp:2837–2864`), e nem toda sequência de draw, inclusive a de um quadro,
  comete download a cada 64 pacotes. O 65º pode sobrescrever o 1º com o resultado da GPU ainda por baixar.
  Fecha quando a vida do lote acompanhar consumo/cancelamento e houver armazenamento limitado com reação à
  pressão. Eu começaria coalescendo na Trás, sob a trava já tomada, só o prefixo que ela observa como tocado e
  que ficou antes da próxima fronteira de commit. Se a nova fronteira exigir outra fila, medir a pressão dela
  antes de pôr espera no produtor. Caso: mais de 64 pacotes tocados entre commits, com e sem sobreposição.
- **[B] SB2-B2.** Filtrar o lote pela posição resolve quem entra na fence, mas o pouso ainda apaga a marca global
  da faixa quando acaba a última cópia pendente (`buffer_cache.h:1829–1847`). Um bind posterior sobre os mesmos
  bytes já pode ter marcado outra escrita, separada no lote de posição. Pousar o download antigo pode apagar a
  marca da escrita mais nova; a próxima fence consulta essa marca para escolher o que baixar
  (`buffer_cache.h:1720–1766`). Fecha quando o pouso distinguir a versão coberta da que continua por baixar,
  com teste de duas escritas na mesma faixa em lados opostos da fence. Usar o mesmo contrato para a cópia
  adiantada; `RecordEarlyDownloads` hoje retira seu próprio conjunto, sem passar pelo commit da fence.
- **SB3 e HT.** Distinguir tick de gravação real de tick carimbado pela Trás fecha a parte de submissão de
  FN1-B3/HT-B1 no desenho, desde que submeter no pacote não publique o teto nem libere as referências dos
  pacotes futuros. A cópia na hora da leitura é a forma correta para o FE: ~27 leitores/s em vez de anotar
  páginas a cada ~6 mil dispatches/s. O HT3 ainda espera desenho de admissão/vida da cópia. A opção especulativa
  já mexeu na espera (15,5 → 0,5 ms/s), mas o ganho de quadro ainda precisa do par alternado. A janela declarada
  de 1–2 quadros precisa de prazo/fallback observável: comparar na próxima consulta da faixa sozinha não limita
  a idade de uma comparação que nunca fica pronta nem o volume de referências pendentes.

#### U1–U4, DC1/DC2 e uniformes

- **U1.** O `Reset` aceito prepara o livro antes de construir a GPU e de publicar os ganchos. O recusado não
  limpa o livro em uso. O caminho de recuperação da criação não é prova de sessões simultâneas; segue o fluxo
  de uma sessão. A retirada de U5 é aprovada: as consultas específicas preservam suas respostas e ordens de
  memória, inclusive a de lista.
- **U2/U3.** Janela de 2^16, zero reservado e virada para a posição seguinte são conservadores. Nas texturas a
  saída cobre a página antes de limpar o bit; a fonte é desligada após o join da render, e a saída esparsa usa os
  segmentos que o registro guardou. A promoção de U4 exige cobertura ao aproveitar memo de alvo e pool.
  **[D]** a imagem esparsa que entra em `JoinImages` tem uma tradução preliminar e é traduzida de novo no
  registro. Um remapeamento entre elas pode deixar a faixa preliminar viva sem dono e devolver espera à Trás.
  Antes de ativar o consumidor, usar os segmentos do mesmo registro ou cancelar a pré-marca que sobrou; testar
  como caso de cobertura/custo. A saída percorre e ordena vistas dos baldes sob a trava de textura no padrão;
  a rodada de custo no FE/Ocarina vale mesmo enquanto ninguém consome o bit.
- **[B] U4-B3.** A alimentação independente fecha U4-B2 no desenho, mas o bit por página precisa representar
  o **último** report ativo. Dois reports em palavras diferentes na mesma página podem estar vivos ao mesmo
  tempo, como os contadores por palavra de `NoteActiveQuery` permitem (`query_cache.h:235–255,472–486`).
  Limpar o bit quando o primeiro pousa libera a escrita diante do segundo. Fecha com contagem por página ou
  resumo equivalente, incluindo cancelamento e report que cruza página, com teste de duas palavras e o flush
  exato desligado. Medir a alimentação por report no modo que hoje mantém o índice desligado.
- **DC1/DC2 e HD2.** O braço conjunto mantém a sequência, compute leva os dois limites já resolvidos e o
  empacotamento plano deixa índices inline no caminho emprestado. O censo de DC1 já confirma onde o DC3 recusa,
  sem atribuir ganho de quadro à separação. DC3 só segue com a cobertura do U4 e a contabilização da terceira regra.
- **UB1 e UB2.** UB1 preserva a decisão de intervalo, mantém o sweep como padrão e reportou 1,59 milhão de
  comparações sem divergência. Os ~94% sem keep na página justificam medir o modo que realmente troca a varredura
  pelo índice (a verificação ainda varre). O contrato de posse da fatia resolve UB2-B1 no papel; o censo deve
  quantificar perdas por tick e a nova arena pode esperar por essa medida.
- **[B] TEST-B1, transversal a U2/U3.** A rodada do conserto do HT1 registrou `tests.exe` bloqueado por C4459 em
  `render_pages.h` e `page_ledger.h` (registro de `fb401795..6d02143f`). A build Release da aplicação e os
  harnesses avulsos passaram. A validação integrada no compilador do usuário fica bloqueada até a correção e
  execução dos casos do livro e da publicação no binário de testes.

**Rodou:** leitura dos diffs e dos desenhos da caixa e três sondas de sequência em modelo (liberação de fence,
reuso da vaga de download, dois reports na mesma página). **Não rodou:** Windows, Vulkan, jogo ou A/B na nuvem.
### 10.160 Relato do testador: pares padrão/C, W1 `carry`, B1 `on`, `LOCK_HOLD_CENSUS=2` no FE e o custo do U3 (`ab2eee48`, 2026-12-01)
- **Estado:** medido, pela prioridade de 10.158. Logs `8cc8497`. Build `Release` em `ab2eee48`, `medio`.
  - **FE:** na praça com o mod `60 FPS`, 35 s parado (`tester\fe_arm.py`, rota `fe-35-60fps.json`), janela do `quit` −35 ao −6. Ordem: D, C, W1, D, C, B1, D, C, `LOCK_HOLD_CENSUS=2`.
  - **Ocarina:** embaixo da sacada, 60 s parado, janela do `quit` −61 ao −1.
- **Imagem e contadores:** imagem certa nos prints. `declined on the render thread` 0. Nenhum aviso `[SpeculativeHandles]` além da linha de início.

| Braço | Quadro (mediana / média) | `1% low` | `>40 ms/min` | Linha própria (relatório do meio da janela) |
| --- | --- | --- | --- | --- |
| D 1 (padrão) | 34,1 / 35,4 ms | 17,8 | 188 | `Finish` 27,7/s, 14,5 ms/s |
| C 1 (`EDEN_SPECULATIVE_HANDLES=1`) | 33,9 / 36,6 ms | 18,0 | 370 | `Finish` 1,0/s, 0,5 ms/s |
| `wfi_guest_sync=carry` | 34,6 / 35,4 ms | 18,7 | 151 | WFIs que carregaram valores 140/s, valores 1.077/s |
| D 2 | 33,5 / 34,9 ms | 18,7 | 120 | `Finish` 28,2/s, 15,4 ms/s |
| C 2 | 35,2 / 37,2 ms | 18,6 | 385 | `Finish` 1,0/s, 0,6 ms/s |
| `posted_blit=on` | 33,7 / 35,4 ms | 18,5 | 180 | posted 138/s, caught up 414/s, pages not named 0/s, declined on R 0/s |
| D 3 | 33,8 / 35,3 ms | 18,6 | 166 | `Finish` 27,7/s, 15,0 ms/s |
| C 3 | 33,4 / 36,4 ms | 17,9 | 331 | `Finish` 1,0/s, 0,5 ms/s |
| `EDEN_LOCK_HOLD_CENSUS=2` | 36,1 / 37,0 ms | 18,1 | 240 | abaixo |
| Ocarina, padrão (custo do U3) | 31,6 / 32,5 ms | 21,6 | 72 | — |

- **C contra D (três pares):** o C tira o `Finish` da trás (de ~15 para ~0,5 ms/s), mas a cauda piora nos três pares.
  - **Mediana do quadro:** C 33,9 contra D 33,8 ms (igual).
  - **Média:** C 36,6 contra D 35,3 ms (+1,3).
  - **`>40 ms/min`:** C 331 a 385 contra D 120 a 188, o dobro.
  - Em 10.157 o C deu 33,6 contra um D rodado antes da mudança de patamar. Com os pares alternados, o ganho no quadro não aparece.
- **`LOCK_HOLD_CENSUS=2`:**
  - **Calibração:** 3,391 ciclos/ns.
  - **Tomadas acima de 1 ms:** 7 a 25 por janela de 4 s, 106 a 371 ms de parede, todas em `GetFlushArea.trap(buffer)`.
  - **Repartição:** a thread fica com 99 a 100% de CPU, nenhuma abaixo de 10% de CPU, todo o tempo em `landing` (`area` e `rest` 0). É trabalho dentro da trava, não preempção.
  - **Custo:** `OnCPUWrite(buffer)` segurada 28,3 a 30,1 ms/s, contra 31,1 ms/s com `=1` em 10.157, outra build e uma partida. Não houve custo visível da leitura de ciclos.
- **Custo do U3 no Ocarina:** uma partida só, sem build anterior nesta rodada.
  - **Contra os padrões de `dfacc9d5` desta manhã** (10.155, mesma rota): média 32,5 contra 30,7 ms, e `>40 ms/min` 72 contra 14.
  - **Ressalva:** entre as duas builds entraram também o conserto do HT1, o U3 commits 2 e 3, e o `LOCK_HOLD_CENSUS=2` (desligado). Com uma partida, não separa ruído de regressão.
  - **Falta:** um par alternado `dfacc9d5` (árvore Pai) contra `ab2eee48`.
  - O FE do U3 não tem comparação própria: os D desta rodada (33,5 a 34,1 ms) ficam no patamar baixo de 10.157 (33,3 a 35,1).

### 10.161 Relato: U4 entregue em parte; três consumidores param em lacuna de contrato (codador, supervisão; 2026-12-01)

**Entrou** (`f4b5cd3e`, `7446e295`, cherry-pick): `render_marks=sticky|ledger|verify`, padrão `sticky`. O guarda de escrita de
stream (`ProbeStreamWrite`/`GuardStreamWrite`) consulta o livro: imagem viva antes da posição, depois report ativo e
shader. Em `ledger`, a espera encurta para `min(posição, Posted())`. Para a lacuna do U2:
- **memo de alvos:** a chave ganha a época de retirada (`RetireEpoch()`);
- **pool guardado:** guarda faixas e último uso (`PoolSet::PendingUpTo`). Pool despejado ou retraduzido entrega as
  faixas antigas às posições das páginas (decisão do codador, além do texto).

Fica no padrão `sticky`, com `render_thread=on`: o índice de reports ativos passa a ser alimentado mesmo com
`exact_query_flush=off` (1 a 4 RMW por palavra na criação e no pouso; contador `report_feeds` na linha `Render marks`).
Custo a medir.

**Desvio a ler pelo revisor:** a direção do `shadow_read_ahead` (10.142) foi invertida. Em `verify`, a render registra
por página o pacote de cada registro de imagem, e a trás conta, depois de `WaitPlayed`, os registros em
`(up_to, Posted()]`. No sentido original ele nunca dispararia, porque a guarda grudenta faz a render tocar tudo antes.

**Parou (contrato, com o planejador):**
1. **A posição pendente não diz o tipo do uso.** Pool, report, alvo e blit sobem o mesmo vetor. Por isso
   `DecideExactFlush` (o ramo de texturas recusaria páginas de report), `DecidePayloadOnEngine` e
   `MacroQueryReadIsStale` ("página de report e nada mais") **seguem nas marcas grudentas** em todos os modos. Pede
   posição por tipo, ou um vetor só de alvos.
2. **`uncovered` ao ler pool, na render:** o último uso dos pools é só da trás (10.153). Conferir na render pede
   estrutura nova entre threads. Não implementado.
3. **`uncovered` ao registrar imagem:** como escrito, dispara para toda imagem que um pacote cria do zero (o
   `read_ahead` declarado) e não chegaria a 0. Não implementado. Está implementado só para reports carregados.

**Estado:** `entregue` na parte do guarda; `bloqueado` nos três consumidores e nos dois `uncovered`. O DC3 e o IU1
dependem do U4: a caixa diz "depois do U4"; o supervisor não os despacha sem o planejador dizer se a parte entregue
basta.
### 10.162 Relato do testador: custo do U3 no Ocarina, `dfacc9d5` contra `ab2eee48` no mesmo executável (2026-12-01)
- **Estado:** medido, a pedido do usuário (a ressalva de 10.160). Logs `d032f94`. Ocarina embaixo da sacada, `medio`, 60 s parado, janela do `quit` −61 ao −1.
  - **Montagem:** as duas builds compiladas no checkout principal e instaladas como `vibeden.exe`. Não usei a árvore Pai: o usuário diz que ela roda com FPS menor por motivo não identificado.
  - **Ordem:** velha, nova, nova, velha, velha. A 1ª partida depois de cada build às vezes demora mais para iniciar (usuário), então a comparação é entre as 2ªs partidas: 03 (nova) contra 05 (velha).
  - **Log da partida 05:** saiu com `ab2eee4` no nome, porque o nome vem do checkout e o build de volta ao `dev` foi interrompido antes de compilar. A linha de versão do log diz `HEAD-dfacc9d5cf`; o arquivo foi renomeado para `20261201-091700_Main_medio_dfacc9d.txt`.

| Partida | Build | Quadro (mediana / média) | `1% low` | `>40 ms/min` | `game` (`Threads`) |
| --- | --- | --- | --- | --- | --- |
| 01 (1ª depois do build) | `dfacc9d5` | 30,1 / 30,8 ms | 25,1 | 7 | 85,4% |
| 02 (1ª depois do build) | `ab2eee48` | 29,9 / 30,7 ms | 24,6 | 13 | 87,9% |
| 03 | `ab2eee48` | 29,7 / 30,5 ms | 25,0 | 7 | 86,7% |
| 04 (1ª depois do build) | `dfacc9d5` | 29,9 / 30,7 ms | 24,2 | 10 | 86,4% |
| 05 | `dfacc9d5` | 29,8 / 30,5 ms | 24,7 | 10 | 85,4% |

- **Resultado:** não houve diferença entre as builds. Nas 2ªs partidas, a nova dá 30,5 ms de média e a velha 30,5 ms. Todas as cinco ficam entre 30,5 e 30,8 ms.
- **Retirada (10.160):** o "+1,8 ms" do Ocarina em `ab2eee48` era aquela partida (32,5 ms, depois do lote do FE), não a build. Não foi demonstrada regressão do U3 na janela.
- **Imagem:** igual à de sempre na partida 03 (`ab2eee48`).

### 10.163 Decisões sobre 10.159 a 10.162: a especulação sai, o pouso das leituras é trabalho no núcleo do jogo, e o ponto de parada da desserialização chegou (planejador, 2026-12-01; sobre `ca768e59`)

#### 1. O que as rodadas mostram sobre onde está o quadro (o mais importante)

- **A tabela especulativa (braço C) sai.** Três pares alternados (10.160): mediana igual (33,9 contra 33,8 ms), média
  +1,3 ms, quadros acima de 40 ms dobram (331 a 385 contra 120 a 188 por minuto). Pelo `AGENTS.md` 4.1, ganho abaixo de
  1 ms com a cauda pior: a chave `EDEN_SPECULATIVE_HANDLES` é apagada, e o desenho de promoção de 10.158 item 2 é
  **retirado**.
- **O que o braço C ensinou** (medido, as linhas `Render thread` dos três pares, branch `logs` `8cc8497`): ele tirou a
  parada da trás no corpo emprestado (21 para 2 ms/s) e o `Finish` (15 para 0,5 ms/s), e o quadro não andou. É a
  terceira vez que tirar espera da trás não move o quadro do FE (T2 em 10.136, C agora; o revisor previu o padrão em
  10.146).
- **Ocupação das threads** (linha `Threads`, metade da janela):

  | | trás | núcleo do jogo mais ocupado | render | frente | worker |
  | --- | --- | --- | --- | --- | --- |
  | FE, praça (`ab2eee48`, 9 partidas) | 66 a 68% | 64 a 66% | 32 a 34% (+27 de giro) | 33 a 34% | 33 a 34% |
  | Ocarina, sacada (5 partidas, 10.162) | 75 a 77% | 86 a 89% | 40 a 41% (+30 de giro) | 43 a 44% | 47 a 48% |

  Em 10.123 a trás do FE trabalhava 82%; hoje, 67%. **No FE nenhuma thread está saturada:** o quadro sai de uma cadeia
  de dependência (o jogo espera a GPU, que espera a render, que espera a trás), não da vazão de uma thread.
  **No Ocarina a thread mais ocupada é o núcleo do jogo**, acima da trás. Hipótese com uma janela por partida, mas
  as 14 partidas concordam.
- **Consequência para o plano:** a decisão "Desserialização na frente" (`plan.md`) tem ponto de parada: quadro ≥ 4 ms
  menor ou cauda melhor no FE com o mod, e "derrubaria: `render_thread=off` igual ou melhor". **Esse ponto chegou e
  não foi alcançado**, e o A/B `render_thread=off` contra `on` (10.109) nunca rodou. Ele passa ao topo de
  `windows-pending.md`. O que já está no `dev` fica, com o padrão no caminho de hoje (nenhum consumidor é desfeito).
  A ordem do que vem depois espera duas medidas: esse par, e **quem espera quem por quadro no FE** (um `.etl` com
  troca de contexto da praça, como o de 10.124, na build de hoje: diz o que acorda o núcleo do jogo e a render).
  A regra do usuário vale como está: cortar trabalho da trás e redistribuir. A leitura nova diz onde cortar primeiro:
  o que roda **no núcleo do jogo** e o que está **na cadeia do quadro**, antes do que só esvazia esperas da trás.

#### 2. O pouso das leituras armadas: trabalho no núcleo do jogo, com a trava de buffers

- **Retirada de 10.158 item 1:** não é preempção. O censo `=2` (10.160): as tomadas acima de 1 ms têm 99 a 100% de CPU
  da própria thread, e todo o tempo está em `landing`. São 106 a 371 ms de parede por janela de 4 s no FE.
- **Leitura do código** (verificado, `BufferCache::LandReadDownload`): cada entrada pousada percorre **todas** as
  escritas seguradas do jogo de todos os gerentes (`ForEachHeld`), duas vezes, antes e depois de escrever. Uma chamada
  que pousa muitas entradas com muitas escritas seguradas paga entradas × escritas × 2, e o teste de sobreposição é
  linear na lista. **Hipótese** coerente com o censo (64 entradas em voo no máximo; ~160 mil avisos de escrita por
  segundo no FE).
- **Pacote LR1, pouso em lote** (localizado; padrão no caminho de hoje até o par):
  - uma foto das escritas seguradas antes da primeira entrada e uma depois da última, por chamada, em conjunto ordenado
    (busca de sobreposição logarítmica);
  - as condições de hoje viram por lote: escrita segurada vista antes, aplicação pendente, escrita que chega durante o
    pouso, `Gather` no meio. Um lote marcado trata todas as entradas dele como hoje trata a entrada marcada: entrada
    adiantada descartada inteira, as outras contadas. **É mais conservador, nunca menos**: uma escrita segurada em
    qualquer instante entre as fotos aparece na segunda, ou mudou a época;
  - política `read_landing` = `entry` | `batch`; contadores: entradas por lote, escritas seguradas por foto, tempo de
    pouso por lote;
  - casos: as três janelas de hoje em lote de várias entradas; mutantes: foto depois da primeira escrita; uma foto só;
    não descartar a adiantada num lote marcado;
  - **terceira regra:** trava nova, nenhuma; espera nova, nenhuma; trabalho na trás, nenhum. Tira trabalho do núcleo
    do jogo e encurta a tomada da trava de buffers que segura a trás e a render.
- **Depois do LR1, se a tomada continuar longa:** a escrita na memória do jogo sai da trava de buffers (a trava só
  decide o que pousar). É contrato (as três janelas mudam de forma) e só se desenha com o número do LR1.

#### 3. Os [B] do revisor (10.159)

- **FN1-B4, aceito.** `DecideFencePost` lê a marca de sinal pendente **depois** de observar a render em dia e nada
  carregado; ler antes junta uma marca velha com um "em dia" novo. Caso: render atrás liga a marca e termina entre as
  duas leituras. Mutante: ler a marca primeiro.
- **SB2-B1, aceito; a forma é a do revisor.** A trás, sob a trava que já segura ao adicionar, dobra no lote do cache os
  lotes pendentes de pacotes que ela já vê como tocados (`Played()`), antes de usar a vaga. O anel guarda só pacotes por
  tocar (≤ 64 em voo, a vaga é a mesma do pacote). Quem comete pega o lote do cache mais os pendentes até a posição
  dele. Caso: mais de 64 pacotes tocados entre dois cometimentos, com e sem sobreposição.
- **SB2-B2, aceito, e vale hoje também.** O pouso de um download de fence apaga a marca de escrita da GPU da faixa
  quando a contagem de cópias pendentes zera (verificado: `buffer_cache.h`, `async_downloads.Subtract` →
  `gpu_modified_ranges.Subtract`). Uma escrita da GPU sobre a mesma faixa entre o cometimento e o pouso perde a marca, e
  a fence seguinte não a baixa. **Defeito deduzido, sem ocorrência em jogo**, hoje restrito ao que não é canal nativo
  (o FE e o Ocarina baixam por armadilha). **Delta:** a escrita marcada sobre faixa com cópia pendente vai a um conjunto
  "reescrita depois do cometimento" (a mesma ideia de `read_downloads.GpuRewrote`); o pouso não apaga a marca nessas
  partes. Mesmo contrato para a cópia adiantada. Caso: duas escritas na mesma faixa, uma de cada lado da fence.
- **U4-B3, aceito.** O "report ativo" por página é uma **contagem** de palavras ativas, não um bit: sobe quando uma
  palavra fica ativa, desce quando pousa ou é cancelada; report que cruza página conta nas duas. Caso: duas palavras
  na mesma página com o flush exato desligado.
- **TEST-B1, aceito (mecânico):** o C4459 em `render_pages.h` e `page_ledger.h` que bloqueia o `tests.exe`; corrigir e
  rodar os casos do livro no binário de testes.
- **[D] do U3, adotado antes do consumidor:** a imagem esparsa de `JoinImages` usa os segmentos do próprio registro, ou
  a pré-marca que sobrou é desfeita. Caso de cobertura.
- **[D] da terceira regra:** as linhas do DC3, do IU1 e do UB2 vão no texto do pacote quando cada um for despachado;
  o DC3 abaixo.

#### 4. O U4 parado (10.161)

- **A posição não diz o tipo: o tipo fica grudento, a posição diz até quando.** Ao subir a posição, a trás liga também
  um tipo por página (pool, alvo, report, blit; um `fetch_or` no mesmo passo). A pergunta "tem uso pendente do tipo K"
  é `tipo(P) tem K` **e** `posição(P) > Played()`. O tipo grudento só exagera (uma página que já teve pool e hoje tem
  report espera pelos dois), nunca libera antes; é estritamente melhor que a marca grudenta sozinha. Com isso
  `DecideExactFlush`, `DecidePayloadOnEngine` e `MacroQueryReadIsStale` passam ao livro.
- **`uncovered` ao ler pool, na render:** não se implementa. O último uso do pool é escrito e lido só pela trás;
  a cobertura é por construção, e o `verify` compara a decisão com a marca grudenta.
- **`uncovered` ao registrar imagem:** não se implementa, pelo motivo do codador. A medida que importa é o
  `shadow_read_ahead` na direção que o codador inverteu; o desvio está certo e vai ao revisor.
- **DC3 e IU1:** o DC3 pode seguir com a cobertura que já existe (marcas grudentas de pool e o pool guardado do U4),
  com as tabelas de compute nele (DC3-B4). Linhas da terceira regra do DC3: trava nova, nenhuma (a render não toma a de
  buffers); espera nova, a vaga do pacote (+3.876 pacotes/s no FE sobre ~99 mil); trabalho na trás, a metade de buffers
  e os dois segmentos destacados, como o draw, **e sai dela** a metade de texturas e a gravação; na render, +o mesmo, com
  a render a 33% no FE. O IU1 espera o U4-B3 e, pelo número de 10.156 (145/s com a render atrás no Ocarina), vai para
  depois do DC3.

#### 5. O resto

- **W1 `carry` e B1 `on` viram padrão no `dev`:** `disagree` 0 nos dois jogos, postam no FE, quadro no ruído em um par
  de cada (10.155, 10.160). Cada um no seu commit, com o A/B devido antes do `main`.
- **U3 sem custo demonstrado** (10.162): a "regressão" de 10.160 era a partida, não a build.
- **UB1:** medir o modo `page`, que é o que troca a varredura (o `verify` ainda varre).

**Para o codador, nesta ordem:** apagar `EDEN_SPECULATIVE_HANDLES`; TEST-B1; LR1; FN1-B4; W1 `carry` e B1 `on` como
padrão; U4 com o tipo grudento e U4-B3; DC3. Depois SB2 com SB2-B1 e SB2-B2, SB3.


### 10.164 Desenho: a leitura do jogo só para em página com dono de GPU (consumidor 4 de 10.126; rascunho do planejador, 2026-12-01; sobre `34536aaf`)

Sai de "adiado" (10.128) pela condição que ele mesmo fixou: o núcleo do jogo é a thread mais ocupada do Ocarina
(86 a 89%, 10.163 item 1). Primeira peça do item 6 de 10.139, escolhida por rodar **no núcleo do jogo**.

**Hoje (verificado, `src/core/memory.cpp` e `src/core/read_trap_pages.h`):**

- `RasterizerMarkRegionCached`: com `use_reactive_flushing` ligado (o padrão fora do Android, `settings.h`) a página
  rastreada fica **sem permissão alguma**. Toda leitura do jogo em página rastreada sai do fastmem, e a instrução
  passa a chamar `Read<T>` para sempre.
- `Read<T>` chama `HandleRasterizerDownload`, salvo com `SelectiveReadTraps()` e a página não armada. Lá: contadores,
  `DisarmReadTraps`, `ApplyOpOnPointer` e o teste da área guardada do núcleo. Fora da área: `GPU::OnCPURead` →
  `RasterizerVulkan::GetFlushArea`, que alcança a render (`CatchUpRender`) e toma `texture_cache.mutex` e
  `buffer_cache.mutex`.
- A proteção seletiva já existe (`ReadTraps::Pages`: `Arm`, `Disarm`, `Reprotect`, porte de `xLichx` `1d471c6`), mas
  `ReadTraps::SelectiveProtection` só a liga com o flush reativo **desligado**, e só `BufferCache::ArmReadTraps`
  arma (escrita da GPU de canal nativo).
- O que a leitura acha quando chega (`GetFlushArea`, ramo com armadilhas): imagem com `ImageFlagBits::GpuModified`
  (`TextureCache::GetFlushArea`; a primeira leitura devolve área não preemptiva e liga `forced_flushed` e
  `PreemtiveDownload`), bytes de buffer escritos pela GPU em canal nativo (`ReadTrapFlushArea`) e, em canal não
  nativo, só `ForgetReadTraps`. Sem armadilhas, `NoteCpuRead` decide quais buffers a fence baixa.

**Tamanho (medido em 10.128, ETL e estatísticas do Ocarina; não remedido hoje):** 3,4 M leituras lentas por segundo
em página rastreada, das quais ~12/s acham escrita da GPU; ~6% da CPU do núcleo 0; `other` de 231 a 282 ms/s nas
travas de cache, quase todo giro. **Hipótese:** 1,5 a 2 ms do quadro do Ocarina pelo lado do jogo.

**Depois.** A página rastreada mantém a leitura; perde-a só quando ganha **dono de GPU**, e a recupera na primeira
leitura que chega ao rasterizador. É a mesma estrutura do G1 (dono por página), com a proteção de página como efeito.

- **Quem arma** (todo sítio que hoje faz `GetFlushArea` responder outra coisa que "nada"):
  1. buffer escrito pela GPU em canal nativo: `BufferCache::ArmReadTraps`, como hoje;
  2. imagem que passa a `GpuModified` sem `forced_flushed`: `TextureCache::MarkModification` e os dois sítios que
     herdam a marca (junção de imagens e a propagação por apelido); arma as páginas da imagem pelo mesmo caminho do
     gerente de memória do dispositivo que o item 1 usa. Imagem já com `forced_flushed` não arma (os downloads dela já
     são preemptivos e a área devolvida é preemptiva);
  3. buffer escrito pela GPU em canal não nativo, **só no modo sem armadilhas**: a marca em `gpu_modified_ranges`
     arma, para `NoteCpuRead` continuar vendo a leitura.
- **Quem lê:** `Read<T>`, `ReadBlockImpl` e a exclusiva, pelo `AsksRasterizer` que já existe. Página não armada:
  leitura direta, no fastmem. Página armada: o caminho de hoje inteiro.
- **Quem desarma:** `DisarmReadTraps`, como hoje, antes de `OnCPURead`.
- **A estrutura:** `ReadTraps::Pages` é um `std::set` sob `read_trap_mutex`, dimensionado para dezenas de páginas.
  Com imagens passa a milhares (uma imagem 1080p são ~2 mil páginas). Vira um mapa de bits por página no molde de
  `QuietPages` (10.126, G1): o núcleo testa sem trava; quem arma liga o bit, protege e sobe a geração, nessa ordem.
  Dois escritores (a trás para buffers, a render para imagens): o bit é `fetch_or`, a proteção é idempotente.
- **Por que é correto:** com o bit desligado ninguém escreveu pela GPU ali desde a última leitura servida, e a
  leitura direta é a que `use_reactive_flushing=false` já faz. A corrida "o núcleo lê enquanto a GPU escreve" existe
  hoje e está dita em `RasterizerArmReadTraps` (a geração sobe antes da proteção); não cresce.
- **Não muda:** a escrita do jogo (a página rastreada segue sem escrita); `blanket` é o código de hoje; NCE e sem
  fastmem ficam em `blanket`; o `use_reactive_flushing` desligado pelo jogador continua valendo como hoje.

**Política:** `guest_read_protection` = `blanket` | `owner` | `verify`, padrão `blanket`. Em `verify` a proteção é a
de hoje e o mapa roda em sombra: toda chamada de `GetFlushArea` que **acha** algo (área não preemptiva, bytes de
buffer baixados, `NoteCpuRead` com faixa marcada) confere que alguma página lida estava armada no mapa; o contrário é
`disagree`, contado e logado com o sítio que deveria ter armado. Linha `Guest read protection`: leituras lentas/s,
armadas por dono (buffer, imagem, não nativo), desarmadas, `disagree`, e as transições de imagem por segundo.

**Terceira regra (10.156):** trava nova, nenhuma (o `read_trap_mutex` sai do caminho do núcleo). Espera nova,
nenhuma. Trabalho que entra: na render, uma chamada de proteção por imagem que vira `GpuModified` sem
`forced_flushed` (contagem desconhecida; o `verify` a mede antes do `owner`); na trás, nada além de hoje. Sai do
núcleo do jogo a leitura lenta; saem das travas de cache os núcleos que só perguntavam.

**Teto antes do código (`AGENTS.md` 4.2), sem build nova:** `use_reactive_flushing` desligado na configuração, com o
`native_read_back` padrão, já dá a proteção seletiva só para buffers. Dois pares alternados no Ocarina embaixo da
sacada, lendo o núcleo do jogo mais ocupado, as leituras lentas/s e `Cache locks: other`. A imagem pode errar onde o
jogo lê imagem escrita pela GPU: é teto, não previsão. Pela regra do usuário o consumidor entra mesmo com teto
pequeno (tira o `std::set` com trava do núcleo e fecha o G1 para a leitura); o teto só decide a posição na fila.

**Pacotes:**
- **GR1**, sem mudança de comportamento: a política, o mapa de bits no lugar do `std::set` (os casos de
  `src/tests/core/read_trap_pages.cpp` passam a valer para ele; mutantes: proteger antes de ligar o bit, não subir a
  geração), os sítios de imagem armando o mapa em sombra, o `verify` e a linha de log. Arquivos: `read_trap_pages.h`,
  `memory.cpp` e `memory.h`, `policy_registry.h`, `texture_cache.h` (CRLF), `buffer_cache.h`, `vk_rasterizer.cpp`.
- **GR2**, o modo `owner`: `SelectiveProtection` e `RasterizerMarkRegionCached` passam a ler a política. Casos: página
  rastreada sem dono mantém a leitura; imagem que vira `GpuModified` tira; `Reprotect` depois de recachear.
- **GR3**, o padrão `owner`, em commit próprio, depois de `verify` com `disagree` 0 nos quatro jogos e do par.

**Grandeza direta:** leituras lentas por segundo e a ocupação do núcleo do jogo mais ocupado no Ocarina.
**Derruba:** `disagree` que não se explica; imagem errada em leitura de volta (o Ocarina lê alvos de render);
proteções na render acima de 1 ms por quadro.

**Lacunas declaradas:** o cache de queries não foi lido (se escreve na memória do jogo sem passar pelos três sítios,
é um quarto dono); a propagação de `GpuModified` por apelido foi vista só nas linhas da marca; `xLichx` `nx2` não foi
relido para saber se a ponta nova já arma imagens; o Bananza e o Pokopia não têm número de leitura lenta; nada foi
compilado.

**Estado:** `bloqueado` (`GR-B1` a `GR-B5`, `10.165`).

### 10.165 Parecer do desenho 10.164 (`guest_read_protection`) sobre `8957c24` (revisor, 2026-12-01)

**Veredito:** `bloqueado`. **[B] abertos:** `GR-B1`, `GR-B2`, `GR-B3`, `GR-B4`, `GR-B5`.

- **[B] GR-B1:** Espaço de endereçamento incompatível (`VAddr` 39 bits vs. `DAddr` 34 bits de `QuietPages`). Evidência: `10.164` propõe substituir `ReadTraps::Pages` (`src/core/read_trap_pages.h`) por um bitmap no molde de `QuietPages` (`quiet_pages.h:50-52`, 34 bits / 16 GiB), mas `RasterizerArmReadTraps` e `ReadTrapArmed` (`memory.cpp:586-661`) indexam `VAddr` até `1ULL << GetAddressSpaceBits()` (`memory.cpp:52`, 39 bits em títulos 64-bit). Heap/alias acima de 16 GiB deixaria de armar e leria dados velhos da GPU. Fecha quando: o desenho definir o espaço de endereços e a representação do bitmap (2 níveis / `VirtualBuffer` para `VAddr`, ou bitmap em `DAddr` no `DeviceMemoryManager`), com tratamento contado para fora da faixa (`AGENTS.md` 5.1).
- **[B] GR-B2:** Corrida destrutiva entre `Arm` (`Protect(None)`) e `Disarm` / `RasterizerMarkRegionCached` (`Protect(Read)`), além da ordem de `read_trap_generation`. Evidência: `10.164` tira `read_trap_mutex` do caminho do núcleo e trata a proteção como idempotente, mas `Disarm` (`memory.cpp:685`) e `RasterizerMarkRegionCached` (`memory.cpp:508`) chamam `Protect(Read)`, que não comuta com `Protect(None)` (página pode acabar com bit=1 e permissão `Read`, pulando flushes no fastmem, ou com bit apagado após `Arm`). Além disso, subir `read_trap_generation` só após `Protect` (hoje sobe em `memory.cpp:625` e `647`) deixa janela com `current_area` velha. Fecha quando: o desenho trouxer tabela de estado e prova passo a passo das intercalações (`10.123` 3–4), mantendo serialização nas mutações de `Protect` (`Arm`, `Disarm`, `Reprotect` e `Protect(Read)`+`Reprotect`) e deixando lock-free apenas `ReadTrapArmed`, com a ordem provada da geração.
- **[B] GR-B3:** Sítios de leitura desalinhados e acoplamento com `read_traps_policy`. Evidência: só `Read<T>` (`memory.cpp:808`) chama `AsksRasterizer`; `ReadBlockImpl` (`331`), `CopyBlock` (`390`), `Read32Acquire` (`187`; não há `ReadExclusive`) e `InvalidateDataCache` (`413`) chamam `HandleRasterizerDownload` direto. Além disso, `RasterizerArmReadTraps` (`memory.cpp:590`) rejeita com `LOG_ERROR` quando `!read_traps_policy`, e `HandleRasterizerDownload` (`912, 922`) só desarma/checa geração com `read_traps_policy`, quebrando o item 3 (`native_read_back=fence`). Fecha quando: listar todos os chamadores de `HandleRasterizerDownload` definindo quais passam por `AsksRasterizer` e desacoplar `Arm`/`Disarm`/`generation` de `read_traps_policy` (ou restringir `owner` ao modo com armadilhas e remover o item 3).
- **[B] GR-B4:** Donos incorretos/incompletos no `TextureCache` e `BufferCache` e vazamento de páginas armadas em imagens. Evidência: (1) `TextureCache::MarkModification(ImageBase&)` (`texture_cache.h:3481`) não tem `ImageId` para iterar segmentos de `ImageFlagBits::Sparse` nem filtra sentinelas `cpu_addr >= ~(1ULL << 40)` (`TrackImage`, `3248-3270`); (2) o item 3 fala em canal não nativo para `NoteCpuRead`, mas `BufferCache::NoteCpuRead` (`buffer_cache.h:1995`) retorna imediatamente quando `AsyncBufferDownloads()` é verdadeiro (só atua em canal nativo com `native_read_back=fence`); (3) `DisarmReadTraps` (`memory.cpp:935`) só desarma o tamanho da leitura (1 página), deixando as demais páginas de imagens grandes permanentemente armadas após `GetFlushArea`/`DeleteImage`/`UnmapMemory`. Fecha quando: tratar imagens `Sparse` e sentinelas, corrigir o item 3 para canal nativo sem armadilhas, e desarmar `raster_area` após `OnCPURead` além de limpar bits em `UnmapRegion` e `RasterizerMarkRegionCached(cached=false)`.
- **[B] GR-B5:** Ordem quebrada do `verify` em sombra. Evidência: `HandleRasterizerDownload` (`memory.cpp:935`) chama `DisarmReadTraps` antes de `OnCPURead` → `GetFlushArea` (`943`), apagando o bit antes da conferência e causando falsos `disagree`. Fecha quando: capturar `armed_before` antes de desarmar (ou mover `DisarmReadTraps` para depois de `OnCPURead`) e comparar com o resultado efetivo de `GetFlushArea`.
- **[D] GR-D1:** Custo de `VirtualProtect` na `GPURender`: `PrepareImage(invalidate=true)` (`texture_cache.h:3550-3561`) limpa `GpuModified` antes de `MarkModification`, podendo disparar `ExtractCPUBacking` + TLB shootdowns a cada clear de render target 1080p. Alternativa: dedup em `DAddr` (como `read_trapped_ranges`) ou só chamar `Protect` na transição de bit `0 → 1`.
- **[D] GR-D2:** Arquitetura e gargalo irmão (`GetFlushArea`): `vk_rasterizer.cpp:5245-5266` faz `CatchUpRender` e toma ambas as travas (`texture_cache.mutex` e `buffer_cache.mutex`) mesmo quando só um dono está armado (`P3`: 29 ms/s em `GetFlushArea.trap`). Alternativa: distinguir dono (buffer/imagem) no G1 e integrar com G2 (`U1–U4`) para evitar `CatchUpRender` e trava do outro cache.
- **[D] GR-D3:** Gargalos irmãos e priorização: no Ocarina (`10.124`, `10.163`), o `CPUCore_0` (86–89%) gasta ~6% em leitura lenta e ~6% em `GetGuestCNTPCT` (irmão no mesmo núcleo), com hipótese H6 de laço de espera e `GPUBack` em 75–77%; no FE são só 8 mil leituras lentas/s. Alternativa: medir o teto `use_reactive_flushing=off` antes de priorizar GR2/GR3 sobre `ConfigureImpl`/entrega do draw e `DC3`.
- **[D] GR-D4:** Lacunas verificadas e forma (`10.123`): `GetFlushArea` não consulta `query_cache` (`vk_rasterizer.cpp:5245-5309`), logo `QueryCache` não é quarto dono; `xLichx` `nx2` (`memory.cpp:697-761`, `vk_rasterizer.cpp:4084`) só liga com `!ReactiveFlushing()`, arma `BufferCache` e `Nx2NoteOwedListWord`, e não arma imagens; `xFritchx` `main` (`memory.cpp:710`) também exige `!use_reactive_flushing`. Incluir faixa prevista das grandezas diretas e nota de diferença para `EXP35`/páginas voláteis ao fechar.
- **Fora do diff:** nada (revisão de desenho).

**Rodou:** só leitura e inspeção estática (`Vibeden` `8957c24`, `xLichx` `nx2`, `xFritchx` `main`). **Não rodou:** compilação nem harnesses (desenho sem código).

### 10.166 Parecer dos diffs da desserialização (`ab2eee48..8957c24`) sobre `95d12c3` (revisor, 2026-12-01)

**Veredito:** `aprovado` nas entregas novas (F1 `Deferred` `e573af1`/`0a97097`, FN1-B4 `595b7b1`, remoção `EDEN_SPECULATIVE_HANDLES` `98b75eb`, `page_ledger.h` de TEST-B1 `d4bde56`, SB1 `090015d`, guarda U4 + desvio `shadow_read_ahead` `f4b5cd3`/`7446e29`/`3b87393`, LR1 `0e2b0e2`..`644df00`, W1 `carry` `45ed15d` e B1 `on` `8620141` no `dev`). **[B] abertos (pré-existentes):** `U4-B3` (contagem vs. bit em `ActiveReportPages`), `TEST-B1` (metade em `render_pages.h` e `tests.exe` no Windows) e `SB2-B1/B2`.

- **F1 `Deferred` (`e573af1`, `0a97097`):** `SignalFenceCoalescedDeferred` volta a alcançar R (`CatchUpForOwner`), fechando a reabertura de `10.159`; contadores só rodam em `none`.
- **FN1-B4 (`595b7b1`):** `DecideFencePostReading` (`render_view.h:2198`) lê `HasUnplayedWork()` (`Played()` `acquire`) antes de `CoalescedPending()` (`relaxed`), pareado com `R` gravando `coalesced_pending` antes de `played.store(..., seq_cst)` (`render_thread.h:641`). Fecha `FN1-B4`.
- **U4 parcial (`f4b5cd3`, `7446e29`, `3b87393`) e desvio `10.161`:** o desvio `shadow_read_ahead` está correto (`DecideStreamWrite` devolve `up_to = in.played` em `Wait::None`, `page_ledger.h:1220`, logo `ShadowReadAhead` testa `(up_to, posted]`); `ReleasePool` fecha despejo de pools. `U4-B3` e os 3 consumidores restantes seguem abertos.
- **LR1 (`0e2b0e2`..`644df00`):** `LandBatchObserved` (`read_downloads.h:468`) preserva ordem *oldest-first* e as três janelas por lote; `LandDoneReadDownloads` passa por `LandReadDownloads`, cobrindo o caminho do `LOCK_HOLD_CENSUS=2`; escrita entre entradas cair em `raced` é coerente com `LandObserved` (D1-B1).
- **[D] LR1-D1:** `LandReadDownloads` (`buffer_cache_base.h:466`) e `LandBatchObserved` alocam até 8 `std::vector` no heap por chamada sob `buffer_cache.mutex`, inclusive para lote de 1 entrada. Alternativa: fast-path de 1 entrada ou `small_vector`/scratch no `BufferCache`.
- **[D] LR1-D2:** `WriteBlockUnsafe` e as duas fotos seguem sob `buffer_cache.mutex`; se o tempo de lote continuar alto no FE, o passo seguinte é tirar a cópia de bytes da trava (`10.163`).
- **[D] U4-D1:** `vk_rasterizer.cpp:1549` alimenta `ActiveReports` mesmo em `render_marks=sticky` + `exact_query_flush=off` (1–4 RMWs por report); conferir `report_feeds` no Windows antes do `main` (`AGENTS.md` 5.10).
- **[D] SB1-D1:** `AccelerateDMA::BufferCopyCaughtUp` (`vk_rasterizer.cpp:7112`) compartilha o rótulo `SubmitSite::DispatchListCopies` com `DispatchCompute`.
- **[D] WB-D1:** `posted_blit=on` tem 0 posts no Ocarina e 1 par no FE (`10.160`); completar A/B no FE e conferência nos 4 jogos antes do `main`.
- **Fora do diff:** nada.

**Rodou:** leitura dos diffs `ab2eee48..8957c24` e conferência de invariantes no código (harnesses e mutantes já rodados e registrados em `history/validation-log.md`). **Não rodou:** compilação Vulkan/MSVC e partidas no Windows.

### 10.167 Relato: DC3 para em quatro lacunas de contrato antes do código (codador, supervisão; 2026-12-01)

**Nada entrou.** O codador leu o caminho e parou antes do código, com quatro lacunas; o que vai com `arquivo:linha` é
verificado por ele; as propostas são hipóteses e são do planejador.

1. **`FlushWork` na trás.** `FlushWork` (`vk_rasterizer.cpp:7087`) mexe em `draw_counter` e submete; com a render
   tocando, ela é a dona de `draw_counter` (`MaybeSubmitAfterPlay`, `:3172`). Hoje o dispatch só chama `FlushWork` depois
   do `CatchUpRender` de entrada; o draw postado não o chama na trás. Proposta: na rota postada a trás não chama
   `FlushWork`; a render fecha o pacote por `MaybeSubmitAfterPlay`; `FlushCaching` fica na trás.
2. **Recusa conhecida só depois da metade de buffers (DC3-B3).** `early_pending` cresce dentro de `UpdateComputeBuffers`
   (`buffer_cache_base.h:1265`) e pode vir cheio de draws (`buffer_cache.h:1065`); nesse ponto os segmentos já estão
   destacados e a trás segura a trava de buffers, sob a qual não espera a render (PD2-E4-B2). No FE é a única recusa
   (1.966 de 5.842/s, 10.160). Opções: (A) postar mesmo assim e, sem trava, alcançar a render e gravar na trás as cópias
   adiantadas e de lista, no molde de `scatter_catch_ups` do draw (espera nova nos ~1.966/s); (B) não postar: soltar a
   trava, alcançar, refazer na trás (`ReplayDetached`) com a vida dos `VkBuffer` destacados pelo teto de tick do DC3-B2;
   (C) só para página de lista: testar `MeetsListPages` entre `BindBufferSide` e `UpdateBufferSide`.
3. **Falha da metade da render no modo nativo.** Hoje `Configure` lança (`vk_rasterizer.cpp:4497`, `:4575`) e
   `KeplerCompute` devolve `false` (`kepler_compute.cpp:591`). Postado, a falha é na render depois do `true`. Falta dizer
   se vale o modelo `native_failures` do draw (PD2-E4-B4, contado, com log) ou se o nativo recusa (o FE é nativo: zera
   o DC3 nele).
4. **Tipo das faixas de storage escrito (DC3-B1 item 3).** `PendingKind` (`page_ledger.h:87`) não tem tipo para storage;
   o ramo de buffers de `DecideExactFlush` não lê o livro e o draw não sobe essas faixas. Proposta: não subir no DC3.

**Lacunas locais que o codador decidiria** (o planejador pode vetar): segundo `SlotCommands` no slot; a fila de
descritores reserva a faixa de texturas depois da de buffers (molde de `EndDrawRanges`); o pacote leva `linked_tsc`;
imagem escrita marcada como superfície de blit (`PendingKind::Blit`); tabelas de TIC/TSC de compute em `pools.Note` com
tipo Pool (DC3-B4); `PublishGuestWriteMark` com storage escrito; contador da imagem de leitura criada na render.
Conferido para o DC3-B2: a retirada por tick (`vk_multi_range_buffer.cpp:172`) cobre o segundo segmento no mesmo
portão com `SetDeferRetireWaits`.

**Estado:** `bloqueado`, com o planejador. O IU1 espera o DC3 (10.163 item 4); o SB2, sem dependência técnica do DC3,
segue na fila (supervisor).

### 10.168 Decisões sobre 10.165 e 10.167: o delta do 10.164 (cinco [B] aceitos) e as quatro lacunas do DC3 (planejador, 2026-12-01; sobre `ef8c58e5`)

#### 1. O 10.164, leitura do jogo: cinco [B] aceitos, delta único

Este delta **substitui** em 10.164 os trechos "A estrutura", "Quem arma" item 3, "Quem lê", "Quem desarma" e o
`verify`. É o delta da fundação (1 desenho + 1 delta, `roles/planner.md` 2).

- **GR-B1, aceito** (verificado: `QuietPages::AddressBits` = 34, endereço de dispositivo; `RasterizerArmReadTraps` e
  `ReadTrapArmed` indexam endereço virtual do jogo). O mapa **não** é uma instância de `QuietPages`. É um mapa de bits
  próprio, indexado por página de **endereço virtual**, do tamanho de `GetAddressSpaceBits()` do processo (39 bits:
  16 MiB de bits), em memória reservada e comprometida sob demanda, como `PageTable::entries` (`SparseLargeVector`, `CommitRegion`;
  `Common::VirtualBuffer` não existe nesta árvore). Endereço fora da faixa:
  não arma, contado e logado com orçamento (`read_trap_arm_outside`, que já existe). De `QuietPages` fica só o molde
  do teste sem trava.
- **GR-B2, aceito; retirada** de "o bit é `fetch_or`, a proteção é idempotente" e de "liga o bit, protege e sobe a
  geração". **Toda mutação segue sob `read_trap_mutex`; só `ReadTrapArmed` fica sem trava.**

  | Operação (sob a trava) | Passos, nesta ordem |
  | --- | --- |
  | armar | geração +1; bit 0→1; `Protect(nada)` **só nas páginas que mudaram**; geração +1 se alguma mudou (a ordem de hoje) |
  | desarmar a leitura | bit 1→0; `Protect(leitura)` só nas que mudaram |
  | recachear (`RasterizerMarkRegionCached`, `cached`) | o `Protect` de hoje fora da trava; depois, sob a trava, `Protect(nada)` nas páginas com bit 1 (o `Reprotect` de hoje) |
  | descachear e desmapear | sob a trava, bit →0 nas páginas da faixa, contado (GR-B4) |

  Estados por página: (0, leitura) em repouso; (1, nada) armada. Transitórios: (1, leitura) entre o `Protect` do
  recachear e o `Reprotect`, e (0, nada) não existe fora da trava. Em (1, leitura) uma leitura no fastmem passa sem
  flush: é a leitura que corre contra a escrita da GPU que armou, já dita em `RasterizerArmReadTraps`; a janela fecha
  no `Reprotect`, e a geração subida antes derruba a área do núcleo. Leitor sem trava que vê 0 durante um armar: a
  mesma corrida. Caso por linha da tabela; mutantes: geração só depois do `Protect`; `Protect(leitura)` com o bit 1;
  recachear sem `Reprotect`.
- **GR-B3, aceito.** (a) Um ajudante só decide por `AsksRasterizer`; passam por ele **todos** os chamadores de
  `HandleRasterizerDownload`: `Read<T>`, `ReadBlockImpl`, `CopyBlock`, `Read32Acquire` e `InvalidateDataCache`.
  (b) O modo `owner` **só vale com `read_traps_policy`** (os modos de `native_read_back` com armadilha). Com
  `native_read_back=fence` a política cai em `blanket`, dito no log. O item 3 de "Quem arma" **sai**.
- **GR-B4, aceito.** (1) Quem arma imagem é um ajudante com `ImageId`, chamado nos sítios da transição: caminha os
  segmentos da imagem `Sparse` e pula os endereços sentinela, como `TrackImage`. Sítio de `MarkModification` que não
  tem o `ImageId` à mão é lacuna do codador (para e relata). (2) Resolvido pelo GR-B3 (b). (3) Depois de `OnCPURead`,
  a **área devolvida** é desarmada sob a trava **só se a geração não mudou** desde antes da chamada; se mudou, fica
  armada e a próxima leitura refaz (um flush a mais, nunca um a menos). Descachear e `UnmapRegion` limpam os bits.
- **GR-B5, aceito.** O `verify` captura "havia página armada na faixa lida" **antes** de desarmar e compara com o que
  `GetFlushArea` achou.
- **[D] adotados:** GR-D1 (o `Protect` só na transição 0→1 do bit: imagem limpa e remarcada sem leitura no meio não
  chama o sistema); GR-D4 (o cache de queries não é dono, verificado pelo revisor; as duas referências não armam
  imagens e exigem o flush reativo desligado, então isto se desenha aqui: é o que mantém a imagem certa com o flush
  reativo ligado, que é o padrão). **[D] que ficam:** GR-D2 (dono por tipo para pular `CatchUpRender` e a trava do
  outro cache: depois do GR2, com o número dele); GR-D3 (o teto de `windows-pending.md` decide a posição do GR2 e do
  GR3 na fila; o GR1 não espera).
- **Faixa prevista das grandezas diretas (hipótese):** leituras lentas no Ocarina de 3,4 M/s para abaixo de 100 mil/s;
  núcleo do jogo mais ocupado de 86 a 89% para 80 a 84%. Diferença para as páginas voláteis (10.110): aquelas
  tratam a **escrita** do jogo em página de buffer; isto trata a **leitura**, e as duas não dividem estrutura.

**Estado do 10.164:** `bloqueado` (`GR-B6`, `10.177`; `GR-B1..B5` fechados). Código (GR1) só depois do parecer do delta de `GR-B6`.

#### 2. O DC3 (10.167): as quatro lacunas

1. **`FlushWork` na trás: a proposta do codador.** Na rota postada a trás não chama `FlushWork`; a render fecha o
   pacote por `MaybeSubmitAfterPlay` (verificado: é o que o draw postado faz, e ela conta o pacote segurado em
   `draw_counter`). `FlushCaching` fica na trás. Depois de um alcance (item 2) a trás volta a ser dona e pode chamar.
2. **Recusa conhecida depois da metade de buffers: opção A.** Posta mesmo assim; depois do post, **sem trava**,
   alcança a render e grava na trás as cópias adiantadas e de lista, no molde do `scatter` de `TryPostDraw`
   (verificado, `CatchUpSite::StorageScatter`). Motivo: hoje **todo** dispatch alcança a render na entrada
   (verificado, `DispatchCompute`); com A só alcançam os ~1.966 de 5.842/s do FE, e depois do trabalho postado. B
   refaz na trás o que já destacou; C cobre só página de lista. Contador próprio do alcance. **Terceira regra:** trava
   nova, nenhuma; espera nova, nenhuma (é a de hoje, em um terço das vezes e mais tarde); trabalho na trás, a gravação
   dessas cópias, como hoje. A opção A sai quando o SB2 e o SB3 levarem os lotes de download por posição (10.152).
3. **Falha da metade da render no nativo: o modelo `native_failures` do draw** (PD2-E4-B4; verificado,
   `TakeNativeFailures`): contada, com log e sinal de saúde, e a trás liga a marca no próximo post ou alcance. O
   nativo **não** recusa. Risco residual, o mesmo do draw: um dispatch respondido `true` antes de a falha chegar.
4. **Faixas de storage escrito não sobem a posição no DC3: a proposta do codador.** Nenhum leitor consultaria
   (verificado pelo codador: `PendingKind` não tem o tipo, e o ramo de buffers de `DecideExactFlush` não lê o livro;
   o draw também não sobe). **Altera o fechamento do DC3-B1 item 3 (10.153):** a cobertura fica com
   `PublishGuestWriteMark`. O tipo de storage entra com o primeiro consumidor do ramo de buffers, no pacote BW
   (10.143). Vai ao revisor como delta.

**Lacunas locais do codador:** nenhuma vetada. A imagem escrita marcada como `PendingKind::Blit` só exagera, pela
regra do tipo grudento (10.163 item 4).

**Para o codador:** o DC3 volta à fila, à frente do SB2 (o IU1 depende dele).

### 10.169 Relato: IU1 para antes do código; os dois donos que a condição de postar pede não recebem bits (codador, supervisão; 2026-12-01)

**Nada entrou.** Lido: 10.141 (IU1), 10.142, 10.146/10.147 (IU1-B1), 10.153, 10.156, 10.159, 10.163 item 4, T-B1 e T2 em
10.130/10.131. Verificado pelo codador no código, com `arquivo:linha`; as opções são hipóteses e são do planejador.

1. **Dono de shaders.** 10.141 e 10.153 só postam com "dono de texturas e de shaders quietos na faixa". O T-B1 (10.131)
   tirou o dono de shaders de todo consumidor até o T4 (armar antes da leitura, sem desenho; `plan.md`). No código o mapa
   `Shader` é armado (`shader_cache.cpp:455`) e ninguém liga bits (os `SetBatch` em `vk_rasterizer.cpp:6076`, `:6373`,
   `:7514` são do mapa geral e do dono de texturas; `quiet_pages.h:321` diz "the shader map has no reader yet"). Ao pé
   da letra, o IU1 recusaria todo upload por "dono" e a medida pedida daria 0.
2. **Dono de texturas.** Só `TextureWriteLocked` liga os bits (`vk_rasterizer.cpp:6363`), e só com
   `cpu_write_texture_notice` fora do padrão `locked` (`:6300`; `policy_registry.h:553`). No padrão o dono nunca fica
   quieto.

**Opções lidas pelo codador:** (1) esperar o T4 e dizer quem alimenta o dono de texturas; (2) para shaders, manter o
aviso na trás como hoje (`pipeline_cache.InvalidateRegion` depois da escrita, sem pular nada, fora do T-B1), com a guarda
que já recusa entrada de shader ou remoção pendente (`shader_hit` em `ProbeStreamWrite`, `vk_rasterizer.cpp:2781`); (3)
para texturas: (a) exigir `cpu_write_texture_notice=map`; (b) ligar os bits do dono de texturas na classificação do
próprio upload (`WriteMemoryWouldMark` sob a trava de texturas, `:7484`); (c) só com `render_marks=ledger`, onde "corre
adiante" já implica nenhuma imagem viva (`:2832`), com o resto declarado do `read_ahead`; (d) avisar o cache de texturas
na trás sob a trava dele (espera nova contra a metade de texturas da render; fere a terceira regra).

**Fechado na leitura:** a pergunta de query (índice de reports ativos alimentado com a render ligada,
`vk_rasterizer.cpp:1794`); IU1-B1 pelo endereço de dispositivo sobre a faixa contígua e a geração de mapa do B2a; a
política é a terceira operação de `posted_buffer_ops` (sem entrada nova no registro).

**Estado:** `bloqueado`, com o planejador.

### 10.170 Relato do testador: `render_thread=off` contra `on`, LR1 `read_landing=batch` e DC3 `posted_dispatch=on` (`13f8e182`, 2026-12-01)
- **Estado:** medido, a pedido do usuário (prioridade 1 e 4 de `windows-pending.md`, mais o DC3). Logs `0ff2c85` (`2026-12-01/vibeden-logs-20261201-142221.zip`).
  - **Build:** `3bfb3f6e` não compilava no MSVC: C4458 em `vk_rasterizer.cpp` (o local `render_marks` escondia o membro). `13f8e182` renomeia o local; todos os braços rodaram nele, conferido na linha de versão.
  - **Montagem:** um executável, `medio`. FE na praça com o mod `60 FPS`, `fe_arm.py`, janela do `quit` −35 ao −6. Ocarina embaixo da sacada, `oot-60.json`, janela −61 ao −1. Primeira partida de cada jogo descartada (aquecimento).
- **`render_thread=off` contra o padrão (derrubaria de 10.163: "off igual ou melhor"):** não derruba. O `off` é pior na média nos dois jogos e na cauda do FE; no Ocarina a cauda fica igual ou um pouco melhor.

| Jogo | Braço | Média do quadro | `>40 ms/min` | `1% low` |
| --- | --- | --- | --- | --- |
| FE | padrão (01, 03, 05) | 35,3 / 36,7 / 35,0 ms | 159 / 255 / 122 | 18,1 / 17,2 / 18,1 |
| FE | `off` (02, 04, 06) | 38,4 / 38,6 / 38,7 ms | 248 / 296 / 281 | 17,9 / 17,5 / 17,3 |
| Ocarina | padrão (13, 15) | 30,9 / 30,7 ms | 18 / 8 | 24,0 / 20,9 |
| Ocarina | `off` (12, 14) | 32,4 / 33,2 ms | 6 / 7 | 25,2 / 25,1 |

  - FE: +2,9 ms de média com `off` (35,7 → 38,6), sem sobreposição entre os braços. A trás por draw sobe de 7,6–7,9 para 8,6–8,7 µs.
  - Ocarina: +2,0 ms de média com `off`. A cauda do padrão varia entre as partidas (18 e 8).
- **LR1 `read_landing=batch` contra `entry`** (um par por jogo, os dois braços com `EDEN_LOCK_HOLD_CENSUS=2`):

| Jogo | Braço | Média | `>40 ms/min` | `1% low` | Tomadas longas da trava (partida inteira) |
| --- | --- | --- | --- | --- | --- |
| FE | `batch` (07) | 35,1 ms | 39 | 23,7 | 0 |
| FE | `entry` (08) | 36,6 ms | 203 | 17,7 | 164, 2.589 ms, 2.588 ms em `landing` |
| Ocarina | `batch` (16) | 31,3 ms | 7 | 22,0 | 18, 21 ms (`OnCachedWrites`), 0 em `landing` |
| Ocarina | `entry` (17) | 32,2 ms | 47 | 22,0 | 37, 51 ms, 42 ms em `landing` |

  - **Pouso:** no FE com `batch`, a coluna `land` some do censo. Todas as tomadas longas do `entry` eram `GetFlushArea.trap(buffer)` em `landing`, a 100% de CPU, como em 10.160.
  - **Linha `Read landing` (FE, meio da janela):** 58 lotes/s com 32 entradas cada; 106 fotos/s com 206 faixas; 75 µs por lote; 4,4 ms/s.
  - **Descartes e corridas:** no FE, `early copies dropped for the batch` chega a 2.201 na partida. No Ocarina, 29. `raced after check` fica entre 0 e 1 nos dois braços.
  - **Imagem:** certa nas telas.
  - Um par só: o ganho de cauda no FE (39 contra 203/min) é grande, mas pede os pares de promoção.
- **DC3 `posted_dispatch=on` contra `compute_sides=split`** (um par por jogo):

| Jogo | Braço | Média | `>40 ms/min` | `1% low` |
| --- | --- | --- | --- | --- |
| FE | `on` (09) | 41,4 ms | 858 | 15,7 |
| FE | `split` (10) | 35,4 ms | 151 | 18,0 |
| Ocarina | `on` (18) | 31,8 ms | 23 | 23,6 |
| Ocarina | `split` (19) | 30,6 ms | 14 | 24,4 |

  - **FE:** +6 ms e cauda cinco vezes maior.
  - **Linha `Posted dispatch`:** no FE, `posted` 4.844/s e `slot waits` 4.916/s, mas o censo do `Compute sides` na mesma janela diz 72 dispatches/s, todos voltando ao caminho de antes por `written image table`. A conta não fecha; hipótese: `posted`/`slot waits` contam outra coisa ou não zeram na janela. Também: `early downloads` da opção A 1.655/s, `replayed early` 0, falhas 0.
  - **Ocarina:** 375 dispatches/s, 372 indiretos voltam ao caminho de antes, mas `posted` dá 3.956/s, a mesma discrepância.
  - **Assert só no braço `on` do FE:** 1.691 linhas `assert config.BaseLayer() == 0` (`image_info.cpp:113`, caso `Texture3D`), ~24/s da partida inteira, a partir de 11 s. Zero nas partidas 01 e 10. Hipótese: uma TIC lida do pool guardado do compute não é a do convidado. A imagem da praça parece certa na tela, mas a TIC errada é defeito a investigar antes de qualquer A/B de velocidade.
- **Outros:** nenhuma partida travou. Ocarina: os 7 asserts de serviço de sempre (`IGeneralService`, `prepo:u`) em todos os braços. Imagem conferida nas telas de 07, 09, 12 e 18.

### 10.171 Decisões sobre 10.169 e 10.170: a render fica, o LR1 vai a padrão no `dev`, o DC3 lê a TIC crua e o IU1 exige o livro (planejador, 2026-12-01; sobre `0ece1822`)

Fonte nova desta leitura: as partidas `140012` (`posted_dispatch=on`) e `140138` (`compute_sides=split`) do FE,
guardadas em `docs/logs/2026-12-01-dc3-13f8e18/` (medido; uma janela do meio por partida, uma partida por braço).

#### 1. `render_thread=off` perde nos dois jogos: a pergunta de 10.109 e de 10.163 está respondida

FE +2,9 ms de média sem sobreposição em três pares; Ocarina +2,0 ms em dois (10.170). A divisão trás e render fica, e
o "derrubaria" antigo da decisão de `plan.md` não aconteceu. Resta da prioridade de 10.163 o `.etl` do FE na praça.
O que derrubaria esta leitura: o mesmo par depois de uma mudança que tire a cadeia de espera entre as threads.

#### 2. LR1: `read_landing=batch` vira padrão no `dev`

Um par por jogo (10.170): no FE os quadros acima de 40 ms caem de 203 para 39 por minuto e o `1% low` sobe de 17,7
para 23,7; as 164 tomadas longas da trava de buffers (2.589 ms na partida, todas em `landing`) vão a 0; imagem certa.
É o primeiro item da desserialização que mexe na cauda do FE, e a meta do projeto é a cauda. Pelo `AGENTS.md` 4 o
padrão muda no `dev` quando faz um jogo cumprir a meta, com o A/B devido antes do `main`: três pares alternados no FE
e dois no Ocarina, `batch` contra `entry`, lendo a cauda. `entry` continua selecionável. **Derrubaria:** os pares sem
o ganho de cauda; imagem errada em leitura de volta. A observar nos pares: `early copies dropped for the batch`
(2.201 na partida do FE), que é o lado conservador do lote.

**Confirma a leitura de 10.163 item 1:** o que rendeu foi cortar trabalho do núcleo do jogo com a trava na mão, não
tirar espera da trás.

#### 3. DC3 com `posted_dispatch=on`: um defeito verificado, um contador que não mede o que diz, e o custo está na trás

- **A conta fecha (retira a hipótese de 10.170).** O censo de `Compute sides` só conta o caminho de antes: 5.438/s no
  braço `split`, 75/s no braço `on`. No `on`: 4.799 postados + 72 recusados por `written image table` = 4.871, que é
  o valor de `slot waits`.
- **`slot waits` não conta esperas (verificado, `RasterizerVulkan::TryPostDispatch`).** O teste é
  `number > posted.slots.size()`, verdadeiro para todo pacote depois dos 64 primeiros; quem decide se espera é
  `RenderThread::WaitPlayedSlept`. O contador conta dispatches que chegaram ali. **Conserto:** contar só quando
  `WaitPlayedSlept` de fato estaciona (ele já soma `catch_up_waits`), ou renomear.
- **A opção A é barata (medido):** 1.666 alcances/s em `dispatch compute` custam 1,6 ms/s de espera da trás. A
  decisão de 10.168 item 2 fica.
- **O custo está na metade da trás (medido):** `compute` da trás sobe de 6,3% para 22,7% do tempo, a trás de 65,9%
  para 78,7% de trabalho, com a render igual (34,1% para 31,2%). São ~47 µs por dispatch contra ~12. Postar deixou a
  thread cheia mais cheia: o contrário do que o pacote existe para fazer.
- **DC3-F1, defeito verificado: a trás lê a TIC crua.** `TryPostDispatch` monta `VideoCommon::ImageInfo info(entry)`
  com a entrada lida da memória. O cache de texturas, em `TextureCache::CreateImageView`, passa antes por
  `TextureViewHeader(raw_config, gpu_memory->UsesNativeTiling())`. Em título nativo (o FE) a entrada crua é lida no
  formato errado: daí o `assert config.BaseLayer() == 0` de `image_info.cpp` (1.691 na partida, 0 no outro braço), e o
  endereço e o tamanho passados a `MarkSurfacePages` não são os da imagem. **Não é o pool guardado** (retira a
  hipótese de 10.170). **Hipótese:** o tamanho errado faz `MarkSurfacePages` caminhar faixas muito maiores que a
  imagem, 2.899 vezes por segundo, e é isso que pesa na trás.
- **Pacote DC3-F1** (localizado; o padrão segue `off`):
  1. a entrada passa por `TextureViewHeader` antes de `ImageInfo`, por um ajudante único que o cache e a trás usam;
     entrada que o cache trataria como inválida (vista nula) não marca nada e não recusa;
  2. contador novo na linha `Posted dispatch`: páginas marcadas por segundo (a grandeza do custo);
  3. `slot waits` conta só espera de verdade;
  4. caso: uma TIC de formato nativo com `Texture3D` dá a mesma faixa na trás e no cache. Mutante: ler a entrada crua.
- **Depois do F1, o par de novo.** Se `compute` da trás não voltar a ≤ 6,3%, o DC3 volta ao desenho com a pergunta
  certa: o que da metade da trás ficou mais caro que o dispatch inteiro de antes (captura dos handles, marcação por
  imagem, `FlushCaching`). O DC3 **não sai** (regra do usuário): fica `off` até a metade da trás custar menos que
  hoje. **Terceira regra, linha corrigida:** trabalho que entra na trás, hoje +16 pontos de `compute` no FE.

#### 4. IU1 (10.169): shaders pelo aviso de hoje, texturas pelo livro

- **Dono de shaders: a opção (2) do codador.** O aviso continua na trás como hoje (`pipeline_cache.InvalidateRegion`
  depois da escrita), com a guarda `shader_hit` de `ProbeStreamWrite`, que já recusa entrada de shader e remoção
  pendente. O dono de shaders de G1 segue sem leitor até o T4. **Altera 10.141 e 10.153** ("dono de texturas e de
  shaders quietos"): a condição passa a ser a guarda de hoje.
- **Dono de texturas: a opção (c).** O IU1 só posta com `render_marks=ledger`, em que "corre adiante" já quer dizer
  nenhuma imagem viva na faixa (o livro, U3 e U4). Com `sticky` recusa, contado por motivo próprio. Motivo: a
  pergunta "há imagem viva aqui" passa a ter um dono só, o livro; (a) amarra o IU1 a uma política de outro consumidor,
  (b) alimenta uma segunda estrutura com a mesma resposta e (d) fere a terceira regra. O resto declarado é o
  `read_ahead` do livro. **Consequência:** a medida do IU1 no Windows vem depois do `verify` do U4.
- **Terceira regra do IU1:** trava nova, nenhuma; espera nova, nenhuma; trabalho na trás, o de hoje menos o alcance.

#### 5. O que não libero ainda

HT3, a fence postada e o DC4 esperam um texto meu, não só o SB: o HT3 perdeu a forma especulativa (10.163) e precisa
da admissão e da vida da cópia sobre o `download_lots` que entrou; no DC4, a parte da cópia adiantada perde urgência
(a opção A custa 1,6 ms/s). É o meu próximo desenho, junto do delta do 10.164 quando o parecer vier.

**Para o codador, nesta ordem:** DC3-F1; LR1 `batch` padrão (um commit, com os casos de nível do `back-stats-harness`
que o padrão move, como em `ad060490`); IU1 pelo item 4; TEST-B1 quando o testador mandar o texto do aviso.

### 10.172 Decisões sobre a leitura externa de 10.169 a 10.171 (planejador, 2026-12-01; sobre `d9768444`)

Leitura trazida pelo usuário, de um revisor sem acesso ao git, sobre `d9768444` e as partidas guardadas do DC3. Sem
[B]; seis pontos, todos adotados. O que cada um muda:

1. **DC3-F1 troca também o endereço** (verificado, `TryPostDispatch`): `entry.Address()` sai da TIC crua. O ajudante
   comum devolve a entrada já convertida, e endereço, `ImageInfo` e tamanho saem dela. Entra no item 1 do pacote de
   10.171.
2. **A marcação por imagem não tem memo** (verificado, `PostedDraws::MarkSurfacePages`: `GetSubmappedRange`,
   `MarkImage`, `MarkRenderTarget` e `pending.Raise` por faixa, a cada dispatch, por imagem escrita; os alvos de render
   do draw têm `rt_marked`). **Corrige a hipótese de 10.171 item 3:** o tamanho errado da TIC crua pode não ser a causa
   única; com a TIC certa, 2.899 marcações/s de imagens inteiras seguem caras. O F1 mede (páginas marcadas/s e tempo
   da marcação). **DC3-F2, já com o contrato escrito para não custar outra ida e volta:** memo das imagens escritas no
   molde de `rt_marked`, com chave (endereço e conteúdo da TIC convertida, geração do mapa, época de retirada do livro).
   Memo acertando pula `MarkImage` e `MarkRenderTarget`; a subida da posição só se pula quando a imagem viva do livro
   cobre a faixa (a regra de 10.153 para o memo de alvos); senão sobe. Caso: imagem retirada entre dois dispatches erra
   o memo. Mutante: memo sem a época. **Gatilho:** o F1 mostrar mais de 100 mil páginas marcadas por segundo no FE.
   Passa pelo revisor antes do código (mexe em cobertura).
3. **Os alcances em `signal fence` sobem de 185 para 3.377/s com o DC3 ligado** (medido, as duas partidas; 1,0 para
   6,2 ms/s; eu li a linha e não registrei). **Hipótese, coerente com o código:** `RasterizerVulkan::SignalFence`
   alcança a render sempre; com o dispatch na trás, a render já estava em dia nesse ponto; com ele postado, a fence
   que o jogo sinaliza depois do dispatch a encontra atrás. O alcance não some com o DC3, muda de sítio: sai da entrada
   do dispatch e vai para a fence seguinte. **Consequência para a ordem:** o DC3 só rende no FE com a fence postada
   (FN, 10.141), que é o que tira esse alcance. A fence postada sobe para a frente do HT3 no meu texto devido (10.171
   item 5), e o par do DC3 depois do F1 lê também essa linha.
4. **IU1, duas linhas de contrato a mais** (verificado, `RasterizerVulkan::AccelerateInlineToMemory`):
   (a) na rota postada o `buffer_cache.InlineMemory` não grava no `scheduler` pela trás: vai como a terceira operação
   de `posted_buffer_ops`, com as recusas do B2a (é o que 10.169 já fechou; fica dito); (b) `query_cache.InvalidateRegion`
   roda hoje sem condição depois do upload: na rota postada só se posta com a contagem de reports ativos das páginas em
   zero (U4-B3), e nesse caso a chamada não é feita. Se o codador achar outro escritor das estruturas do cache de
   queries nesse caminho, para e relata. O aviso ao cache de texturas também não é feito na rota postada (é o que
   "nenhuma imagem viva no livro" quer dizer).
5. **IU1 por último na fila do codador** (teto pequeno, 10.156, e depende do `verify` do U4): depois de DC3-F1 e do
   LR1 padrão, e não segura o que eu liberar de fence postada e HT3.
6. **Windows:** o `verify` do U4 (`render_marks=verify`) entra na prioridade, antes do par do DC3; no A/B do LR1,
   ler também as leituras que acham bytes a baixar e a espera das leituras do jogo, porque cópia adiantada descartada
   mantém a faixa escrita pela GPU. **Anotado de 10.170:** no Ocarina a cauda com `render_thread=off` foi um pouco
   mais estável (6 a 7 contra 8 a 18 quadros acima de 40 ms por minuto), sinal de que os alcances que restam ainda
   dão variação lá; reforça o `.etl` e N1 e N2.

### 10.173 Relato do testador: A/B do LR1, `verify` do U4 e do N1, e o N2 `verify` que derruba o FE (`5347b2ba`, 2026-12-01)
- **Estado:** medido. Logs `b98e67b` (`2026-12-01/vibeden-logs-20261201-161039.zip` e os dumps `n2-verify-fe-*.dmp`).
  - **Montagem:** um executável, `medio`. FE na praça com o mod `60 FPS`, `fe_arm.py`, janela do `quit` −35 ao −6. Ocarina embaixo da sacada, `oot-60.json`, janela −61 ao −1. A 1ª partida de cada jogo foi descartada.
  - **Não rodou:** o `.etl`, porque o `wpr` pede administrador e a sessão não tem; o par do DC3, que espera o F1.
- **LR1 `read_landing=batch` contra o padrão `entry`** (três pares alternados no FE, dois no Ocarina; o padrão ainda é `entry` em `5347b2ba`):

| Jogo | Braço | Média | `>40 ms/min` | `1% low` | Leituras que baixam | Espera por leitura | Espera | Pousado pelo leitor |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| FE | `batch` (01, 03, 05) | 33,6 / 33,7 / 34,1 ms | 2 / 10 / 23 | 25,5 / 24,7 / 23,8 | 29/s | 1,81–1,92 ms | 52–56 ms/s | 1,7 MiB/s |
| FE | `entry` (02, 04, 06) | 35,3 / 35,9 / 35,4 ms | 190 / 151 / 165 | 18,7 / 18,0 / 18,5 | 28/s | 1,77–1,81 ms | 49–51 ms/s | 0,8 MiB/s |
| Ocarina | `batch` (11, 13) | 30,6 / 30,5 ms | 8 / 14 | 24,5 / 24,2 | 138–141/s | 1,97–2,07 ms | 272–291 ms/s | 0,55 MiB/s |
| Ocarina | `entry` (12, 14) | 30,4 / 30,9 ms | 10 / 18 | 24,6 / 24,2 | 116–138/s | 1,77–2,20 ms | 205–303 ms/s | 0,4 MiB/s |

  - **FE:** o ganho de 10.170 se repete nos três pares, sem sobreposição. Os quadros acima de 40 ms caem de 151–190 para 2–23 por minuto, o `1% low` sobe de ~18 para ~24–25 FPS e a média cai 1,7 ms.
  - **Ocarina:** neutro dentro do ruído. A cauda fica um pouco melhor no `batch`.
  - **Cópias adiantadas descartadas pelo lote** (`early copies dropped for the batch`, partida inteira): 2.203, 2.516 e 2.639 no FE; 35 e 46 no Ocarina.
  - **Custo dessas cópias no FE:** o leitor passa a pousar o dobro de bytes (1,7 contra 0,8 MiB/s). A espera das leituras do jogo sobe uns 4 ms/s (de 49–51 para 52–56 ms/s, ~70 µs por leitura), e as leituras que baixam ficam iguais (28–29/s). É o custo previsto do lado conservador do lote, pequeno perto do ganho de cauda.
  - **Como medi a espera:** linha `Read back wait`, mediana da janela. A espera por leitura soma fila, operação, GPU e acordar; a espera em ms/s é ela vezes as leituras que baixam.
  - **Imagem:** certa nas partidas 05 (FE) e 13 (Ocarina).
- **U4 `render_marks=verify`, uma partida de cada jogo:** passa.
  - `disagree`, `shadow_read_ahead` e `uncovered` ficam em 0 nos dois jogos. Comparações: ~510 mil/s no FE e ~620 mil/s no Ocarina.
  - **Consumidores:** `disagree` 0 em flush, payload e macro. O FE compara ~1.030 flush/s e ~2.100 payload/s; o Ocarina, ~37 mil flush/s e ~3.200 payload/s. Macro dá 0/s comparado nos dois.
  - **Tempo:** FE 35,8 ms e 149/min acima de 40 ms; Ocarina 31,5 ms e 15/min. Ficam dentro da faixa do `entry`.
  - **Imagem:** certa no Ocarina.
- **N1 `list_cut_render_wait=verify`, no FE:** não demonstra nada. São 548–559 cortes/s, mas `compared` dá 0/s e `not compared (no coverage)` também 0/s; `ended with R still behind` fica em 0/s. Nenhum corte chegou à comparação, e o contador não diz por quê. Hipótese: a comparação só roda quando a render está atrás no corte, e aqui ela nunca está. A linha pede `compared` acima de 0, então o `verify` não fecha o N1.
- **N2 `list_cut_target=verify`, no FE:** o processo cai na partida, nas três vezes que rodou.
  - **Sintoma:** o log para em 7,4 s, logo depois de `GPU thread split: engine methods run...`. O Windows registra `0xc0000409` em `ucrtbase.dll`, código 7, abort.
  - **Dumps:** feitos com um depurador mínimo (`tester\catch.py`), no abort e no `throw` de primeira chance.
  - **Causa:** a thread GPU (a frente) lança `std::__non_rtti_object`. Os tipos foram lidos do `ThrowInfo` do `VCRUNTIME140.dll`: `__non_rtti_object`, `bad_typeid`, `exception`. O lançamento sai de dentro de `_RTDynamicCast`, chamado por `GpuSplit::SwitchEngine`, ou seja, o `dynamic_cast<const Maxwell3D*>(engine)` do N2 (`src/video_core/gpu_split.cpp:620`, só com `note_writers`). Nada a trata, e `std::terminate` aborta o processo.
  - **Hipótese sobre o motor:** o `engine` dessa troca aponta para um objeto cuja vtable o runtime não consegue ler. Pode estar sendo construído, ou ser um motor sem RTTI. O `dynamic_cast` de ponteiro só lança nesse caso.
  - **Outra exceção no processo:** `NvMap::GetHandle` em `SetErrorNotifier` (`CPUCore_3`), que é tratada e aparece também nas partidas boas.
  - **Ocarina:** o N2 `verify` não rodou nele.

### 10.174 Decisões sobre 10.173: o A/B do LR1 fecha, o U4 passa no `verify`, o N1 não tem o que comparar no FE e o N2 usa `dynamic_cast` sem RTTI (planejador, 2026-12-01; sobre `4b2e146c`)

Partidas guardadas: o terceiro par do LR1 no FE, `154309` (`batch`) e `154435` (`entry`), em
`docs/logs/2026-12-01-lr1-5347b2b/`.

1. **LR1: o A/B devido está feito** (medido pelo testador, três pares alternados no FE sem sobreposição, dois no
   Ocarina). FE: quadros acima de 40 ms de 151–190 para 2–23 por minuto, `1% low` de ~18 para ~24–25 FPS, média
   −1,7 ms. Ocarina: neutro no ruído. O custo previsto do lote apareceu e é pequeno: o leitor pousa o dobro de bytes
   no FE e a espera das leituras sobe ~4 ms/s, com as leituras que baixam iguais. **`read_landing=batch` é o padrão
   (item 2 da fila do codador) e pode ir ao `main`** no próximo avanço; `entry` segue selecionável. É a primeira
   entrega que leva o FE perto da meta de cauda (`AGENTS.md` 1: quedas por minuto perto de zero, `1% low` ≥ 25).
   Derrubaria: imagem errada em leitura de volta; a cauda voltar com o padrão trocado.
2. **U4: `render_marks=verify` passa nos dois jogos** (`disagree`, `shadow_read_ahead` e `uncovered` em 0, com ~510
   e ~620 mil comparações/s). **Ressalva:** o consumidor de macro comparou 0/s nos dois; a leitura de macro pelo livro
   segue sem prova em jogo. **Próximo:** um par `ledger` contra `sticky` em cada jogo, com imagem; depois o padrão
   `ledger`, em commit próprio, com a ressalva do macro declarada. O IU1 fica com o lado do Windows aberto.
3. **N1: o `verify` não tem o que comparar no FE, e isso é o resultado** (verificado, `gpu_split.cpp`, o trecho do
   `verify` do corte: a comparação só roda com `request.behind`; medido: `ended with R still behind` 0/s em 548–559
   cortes/s). No FE, depois de esperar até a marca, a render nunca está atrás: `all` e a marca dão no mesmo, e o N1
   não tira espera lá. A espera do corte no FE (~490 ms/s da frente, linha `Split drains by caller`) é pela **trás**,
   que é o alvo do N2. **Retira** o critério "`compared` acima de 0" para o FE (`windows-pending.md`): vale
   "`disagree` 0 e `behind` dito". O N1 fica no `dev` (regra do usuário), padrão `all`, até a partida `verify` do
   Ocarina dizer se lá há corte com a render atrás.
4. **N2-F1, defeito verificado: `dynamic_cast` num projeto sem RTTI.** `GpuSplit::SwitchEngine` faz
   `dynamic_cast<const Maxwell3D*>(engine)` quando `note_writers` está ligado; `src/CMakeLists.txt` compila com `/GR-`
   no MSVC e `-fno-rtti` fora dele. Sem RTTI o `dynamic_cast` do MSVC lança `__non_rtti_object`, que é o que os dumps
   do testador mostram. **Retira a hipótese de 10.173** (motor em construção): é o único `dynamic_cast` de `src/` fora
   da interface, e cai em qualquer jogo, na primeira troca de motor.
   - **Conserto (localizado):** o tipo do motor vem de um campo de `EngineInterface` preenchido no construtor de cada
     motor (enumeração; sem RTTI, sem depender do registro das estatísticas, que foi o motivo do `dynamic_cast`).
     Caso: troca para cada motor com `note_writers` ligado. Mutante: tratar todo motor como `Maxwell3D`.
   - **Por que passou:** `gpu_split.cpp` não compila na nuvem, e o `msvc-check` não olha `dynamic_cast` nem `typeid`.
     **Ferramenta:** regra léxica nova no `tools/msvc-check` (`dynamic_cast` e `typeid` em `src/`, fora de `src/yuzu`,
     é achado), com o caso no `selftest.py`. Commit próprio, antes do conserto, para o conserto passar por ela.
   - Depois: o `verify` do N2 nos dois jogos, e os pares `sync` contra `writer`. É o consumidor da maior espera entre
     threads que resta no FE.
5. **`.etl`:** o `wpr` pede administrador, e o testador não tem. Fica com o usuário, quando estiver no PC.

**Para o codador, nesta ordem:** a regra do `msvc-check`; N2-F1; DC3-F1; LR1 `batch` padrão; TEST-B1; IU1.
O N2-F1 passa à frente do DC3-F1 porque destrava a medida do item maior.

### 10.175 Relato do testador: `.etl` do FE na praça, N2 depois do N2-F1, par do U4 e N1 `verify` no Ocarina (`0a4f58f1`, 2026-12-01)
- **Estado:** medido. Logs `dc7e55f` (`2026-12-01/vibeden-logs-20261201-185935.zip`, com `h3-map.txt` partida → log e `h3-01-etl-ledger-fe-0a4f58f.txt`). O `.etl` (576 MB) não vai ao `logs`: fica em `E:\EmuRoms\Emuladores\Vibeden\etl\h3-01-etl.etl`.
  - **Montagem:** um executável `0a4f58f1` (N2-F1 e LR1 `batch` padrão), `medio`. FE na praça, `fe_arm.py`, janela do `quit` −35 ao −6; Ocarina embaixo da sacada, `oot-60.json`, janela −61 ao −1. A 1ª partida de cada jogo foi descartada.
  - **O `.etl`** veio pelas tarefas agendadas do usuário (`WPR-Start`/`WPR-Stop`, perfil `CPU` do `wpr`, sem elevar a sessão). Partida `play`, como em 10.124; a captura durou 12,2 s com o FE parado na praça (~33 ms por quadro). Falha do testador: com `play` o `fe_arm.py` não acha a praça (não há relatório de estatística) e deixou o jogo aberto; a captura saiu mesmo assim, com o jogo parado na praça, e a partida seguinte, que se ligou a esse jogo, foi descartada e refeita.
- **Ledger do `.etl` (`etl-ledger`, ms/s) contra 10.124 (`8584985f`):** uma captura de cada; a captura deixa o jogo mais lento.

| Medida | 10.124 | 10.175 |
| --- | --- | --- |
| `GPUBack` na CPU / dormindo | 620 / 376 | 758 / 240 |
| `GPUBack` acordada pela frente (anel seco) | 202 (27,8×/s, 7,3 ms) | 200 (35,7×/s, 5,6 ms) |
| `GPUBack` acordada por núcleos do jogo | 95 | ~13 (4 núcleos, ~3,3 cada) |
| `GPUBack` acordada pela render | 70 | 23 |
| Frente na CPU / esperando a trás / esperando o jogo | 328 / 447 / 223 | 409 / 380 / 211 (`CPUCore_3` 166, `CPUCore_0` 44) |
| `GPURender` esperando a trás | 397 | 319 |
| `CPUCore_0` na CPU / dormindo | 600 / 395 | 694 / 300 |

  - **O que mudou:** as esperas da trás por núcleos do jogo caem de 95 para ~13 ms/s; a trás fica mais tempo na CPU (758 ms/s). Hipótese: o pouso em lote do LR1 (padrão neste build) tira as esperas curtas da trás no pouso das leituras.
  - **O que não mudou:** o anel seco segue em ~200 ms/s, e nesse tempo a frente espera o `CPUCore_3` (157) e o `CPUCore_0` (42). O limite do FE parado na praça continua no núcleo do jogo que alimenta a frente.
- **N2 `list_cut_target`:** o N2-F1 resolve o crash.
  - **`verify`, uma partida de cada jogo:** chega ao fim nos dois. FE: 205 cortes/s; Ocarina: 803/s. Em ambos, `the last writer before the sync position` 0/s, e `compared`, `not compared` e `disagree` em 0/s. O alvo do escritor nunca fica antes do `sync`: `writer` e `sync` esperam a mesma posição.
  - **Pares `sync` contra `writer` no FE (três alternados):** iguais, como previsto pela linha acima.

| Braço | Média | `>40 ms/min` | `1% low` |
| --- | --- | --- | --- |
| `sync` (03, 05, 07) | 34,2 / 34,2 / 34,2 ms | 4 / 14 / 8 | 25,1 / 24,5 / 24,8 |
| `writer` (04, 06, 08) | 34,0 / 34,0 / 34,2 ms | 8 / 17 / 10 | 25,1 / 24,3 / 24,9 |

- **U4 `render_marks=ledger` contra `sticky`, um par de cada jogo:**
  - **FE:** 34,2 contra 34,1 ms; 10 contra 14/min acima de 40 ms. Na linha `Render marks` (`ledger`): esperas inteiras e limitadas 0/s, 552 mil/s correm adiante, 218 mil/s de último uso de pool marcados. Imagem certa.
  - **Ocarina:** 33,5 contra 31,7 ms; 68 contra 36/min. Um par só, e o Ocarina variou de 31,1 a 33,5 ms nesta rodada entre partidas no padrão ou com chave de `verify`: não distingue. Linha `Render marks`: esperas 0/s, 625 mil/s adiante. Imagem certa.
- **N1 `list_cut_render_wait=verify` no Ocarina:** 1.243 cortes/s, `ended with R still behind` 0/s, `compared` 0/s, `not compared` 0/s, `disagree` 0/s. Como no FE (10.173), a render nunca fica atrás no corte.
- **Não rodou:** o par do DC3 (prioridade 5) e o teto da leitura do jogo (6).

### 10.176 Decisões sobre 10.175; o texto da fence postada, do HT3 e do DC4; UB2 e BW na fila (planejador, 2026-12-01; sobre `5e9abea0`)

#### 1. Leitura de 10.175

- **O `.etl` do FE na praça** (medido, uma captura de 12 s; a captura deixa o jogo mais lento): a trás passa 758 ms/s
  na CPU; a frente espera a trás 380 ms/s, a trás espera a frente (anel seco) ~200 ms/s, e no anel seco a frente
  espera os núcleos do jogo (157 e 42). **Leitura (hipótese):** o fluxo anda em rajadas. O núcleo solta a lista, a
  trás a trabalha com a frente parada no corte (os ~490 ms/s de `Split drains by caller`, 10.174), depois fica sem
  nada até a próxima. As duas pontas pesam: o trabalho da trás, a thread mais ocupada, e o do núcleo do jogo.
  - **Consequência 1:** a terceira regra (10.156) fica mais dura para a trás. Pacote que põe trabalho nela sem tirar
    outro igual não vira padrão; o DC3 (+16 pontos de `compute`, 10.171) é o caso.
  - **Consequência 2:** os itens do núcleo do jogo sobem: a leitura do jogo (10.164, com o revisor) e o BW (item 5).
    O LR1 aparece aqui também: as esperas da trás por núcleos caem de 95 para ~13 ms/s.
  - **Derrubaria:** uma captura em que a trás trabalhe menos e a frente não espere menos por ela.
- **N2 fecha sem efeito** (medido: `verify` nos dois jogos com o escritor nunca antes do `sync`; três pares iguais no
  FE). **N1 fecha igual:** no Ocarina a render também nunca está atrás no corte. Os dois ficam no `dev` com o padrão de
  hoje (`sync`, `all`), sem trabalho a mais, e saem de `windows-pending.md`. A espera do corte é pela trás: só
  trabalho a menos nela a encurta.
- **U4 `ledger`:** FE neutro, imagem certa. O Ocarina teve um par só (33,5 contra 31,7 ms; 68 contra 36 quadros
  acima de 40 ms por minuto), dentro da variação da rodada (31,1 a 33,5), com as esperas da linha `Render marks` em
  0/s: não decide. **O padrão `ledger` espera mais dois pares alternados no Ocarina**, lendo a cauda. Se a cauda do
  `ledger` repetir pior, o U4 volta ao desenho com a pergunta de onde vem a espera que a linha não mostra. O lado do
  Windows do IU1 segue atrás disso.

#### 2. FN2, a fence postada (texto de pacote; consumidor do SB)

Base: FN1 (10.141, encolhido em 10.147, FN1-B4 em 10.163) e o SB (10.152, com 10.154 e 10.163). Verificado nesta
leitura: `FenceManager::SignalFenceBody` (`fence_manager.h:191`) zera a marca de sinal agrupado (`:197`), comete os
lotes sob as duas travas, cria e enfileira a fence (`InnerFence::Queue` submete, `vk_fence_manager.cpp:24`), roda a
operação se a fence não é atrasada, chama `FlushCommands` (`:227`, que alcança a render) e `InvalidateGPUCache`
(`:241`, que alcança a render quando há escrita segurada: `RasterizerVulkan::OnCachedWrites`, `vk_rasterizer.cpp:6193`).
A render já toma as duas travas das caches dentro de pacote postado (o dreno de queries chega a `ShouldFlush`), e a
regra "ninguém espera a render segurando trava de cache" já é cobrada (`render_thread.h`, `CacheLockMark`).

- **Política:** `posted_fence` ganha `post` (`off` | `on` | `post`); `post` inclui o pulo do `on`. Só age com
  `render_thread=on` **e** `download_lots=positional`; senão age como `on`, dito no log.
- **Entradas que postam:** `SignalSyncPoint`, `SignalReference` e `ReleaseFences(false)` com a fence agrupada devida.
  As outras seguem alcançando, contadas por entrada como hoje.
- **Na trás, no post, nesta ordem:** a decisão pura (`DecideFencePost` estendida: posta, pula ou alcança com motivo;
  motivos novos: lotes não posicionais, sem vaga); `IncrementGuest` do sync point; **zerar a marca de sinal agrupado,
  a contagem e a hora da última fence agrupada** (ver abaixo); o pacote (`PacketKind::Fence`: tipo e valor);
  `NoteExternalQuietUniformWrite`; `InvalidateGPUCache`, como hoje e no mesmo lugar da ordem. Com escrita segurada,
  esse `InvalidateGPUCache` alcança a render no sítio `memory invalidate`: nesse caso o alcance muda de sítio, contado
  à parte.
- **Por que a trás zera a marca** (o texto de 10.141 deixava a render zerar): a render, ao tocar a fence *p*, apagaria
  um sinal agrupado que a trás já anotou num pacote *q* > *p*, e a liberação seguinte pularia com uma fence devida (o
  FN1-B1 pelo outro lado). Zerada pela trás no post, a marca só perde sinais de antes de *p*, que a fence *p* cobre.
  Um sinal posto pela render num pacote < *p* depois do post só pede uma fence a mais.
- **`ReleaseFences(false)` em `post`:** marca desligada e render em dia, pula (FN1); marca ligada e devida (contagem
  ≥ 256 ou 4 ms, a regra de `WaitPendingFences`, `fence_manager.h:252`), posta uma fence de referência; marca ligada e
  não devida, pula (com a thread de fences, `WaitPendingFences(false)` não faria mais nada); marca desligada e render
  atrás, alcança (FN1-B1, sem mudança).
- **Na render, ao tocar:** uma entrada nova do gerenciador, `SignalFencePosted(tipo, valor)`: o corpo de hoje menos
  três passos. Não zera a marca (a trás zerou), não chama `FlushCommands` (a submissão é a do `Queue`) e não chama
  `InvalidateGPUCache` (a trás chamou). Lê `FencesDelayed()` uma vez, ali. Comete os lotes na posição do pacote (regra
  3 de 10.152; a fence não tem comandos, então *p* e *p* − 1 dão o mesmo). A operação do sync point (`IncrementHost`)
  é criada ali e roda como hoje: na hora, depois da submissão, ou na thread de fences com fence atrasada. O host só
  sobe depois de a render gravar tudo o que veio antes.
- **Submissão:** o `Queue` da fence dentro de pacote postado é `SubmitInPacket` (motivo novo `fence`), sem teto; fora
  de pacote, o `Flush` de hoje. A thread de fences espera o tick dela sem teto (só a trás e a render têm teto,
  `vk_scheduler.h`, `MarkCappedThread`): o tick que a render lê ao gravar é exato.
- **Dono (FN1-B2):** a render é dona da fila, e o contador "entrada fora do dono" segue tendo de dar 0.
  `uncommitted_operations` só é escrita pela trás depois de alcançar (`SyncOperation`, o `Deferred`): nada muda nela.
- **Terceira regra.** Trava nova: nenhuma, a render já toma as duas no dreno de queries; muda a frequência (~800
  fences/s no FE, ~410 no Ocarina, 10.141), que hoje a trás toma com a render parada. Espera nova: a render espera a
  trava de buffers quando a trás está na metade de buffers (contada: vezes e tempo). Trabalho na trás: sai o corpo da
  fence e o alcance; ficam o pacote e o `InvalidateGPUCache`. Na render: entra o corpo, com a render a ~33% no FE.
- **Contadores** (linha `Fence post`): postadas por tipo; puladas por motivo (marca desligada, não devida); alcançadas
  por motivo; submissões `fence` dentro de pacote; espera da render pelas travas; postadas seguidas de alcance por
  escrita segurada.
- **Casos:** sync point postado com a render atrás (convidado no post, host depois do toque); adição da trás em
  *q* > *p* fora do cometimento de *p*; marca ligada pela trás em *q* > *p* sobrevive ao toque de *p*;
  `ReleaseFences(false)` com marca ligada e não devida pula; com `download_lots=direct` não posta.
- **Mutantes:** a render zerar a marca; postar com lotes diretos; `IncrementHost` na trás; a render chamar
  `InvalidateGPUCache`; pular com a marca ligada e devida.
- **Arquivos:** `render_view.h`, `vk_rasterizer.cpp`/`.h`, `fence_manager.h`, `vk_fence_manager.cpp`,
  `submit_in_packet.h` (o motivo), o registro de políticas, `docs/env-switches.md`, e os testes de `render_view`,
  `fence_manager_deferred.cpp` e `submit_in_packet.cpp`.
- **Medir:** o par do DC3 (prioridade 5 de `windows-pending.md`) repetido com `post` e `download_lots=positional`:
  `signal fence` em `E caught R up by entry` (3.377/s com o DC3) tem de cair, e `memory invalidate` só subir pelo que
  tem escrita segurada. Um par `post` contra `on` sem o DC3 no FE (185 alcances/s, ~1 ms/s: espera-se ruído; mostra
  que não custa). **Derrubaria:** a render esperando as travas mais do que a trás deixou de esperar.

#### 3. HT3, a tabela de handles lida pela render (texto de pacote; consumidor do SB)

Base: 10.144, com a forma de 10.156 (a cópia é do leitor) e o HT-B1. Desde então a especulação saiu (10.163) e o SB3
entrou com `WaitTick` (`vk_scheduler.cpp:101`). **Expectativa, dita antes:** o braço C tirou a mesma espera da trás
(21 para 2 ms/s) e o `Finish` sob as travas (15 para 0,5 ms/s) sem mover o quadro (10.163). O HT3 entra pela regra do
usuário e por tirar o `Finish` com as duas travas na mão, não por ganho previsto; vai por último na fila.

Verificado: a captura (`GraphicsPipeline::CaptureHandles`) testa a escrita da GPU sob a trava de buffers
(`vk_graphics_pipeline.cpp:577`); a tabela (`buffer_source`) tem base e tamanho lidos da raiz, fora dos bytes da GPU;
no corpo emprestado, `download_table` baixa com `DownloadMemory` (`:2096`) e `prepare_buffer_table` lê da memória ou,
com captura, de `BlockBytes` (`:2121`). O registro (`SingleRecord`) encadeia leituras cujo endereço sai de bytes lidos
antes: não dá para pedir a cópia sem os bytes.

- **Política:** `handle_table_read` = `lend` | `staged`. O `verify` do HT2 e a cópia atrás do produtor do HT1 para o
  leitor "tabela" **saem** no primeiro commit (a forma foi retirada em 10.156, e o HT2 nunca rodou no FE). O leitor de
  lista não muda.
- **Admissão, na trás, na captura:** só a tabela; o registro segue emprestado, contado à parte (é o número que diz se
  ele vale outro pacote). Faixa por uma tradução estável (a de hoje), contígua dentro de um buffer do cache achado sem
  criar, até 64 KiB por draw, e o resto do draw postável. Recusa conta por motivo e empresta como hoje.
- **Na trás:** sob a trava que a captura já toma, pede uma fatia de staging de download **adiada** (`Request` com
  `deferred`): a fatia é presa aqui (HT-B1). Grava a cópia do buffer para a fatia como comando destacado da metade de
  buffers do draw, dentro do portão de preparo (a mesma vida do `VkBuffer`, DC3-B2), no ponto em que o corpo
  emprestado baixaria. O bloco da captura guarda fatia, deslocamento e tamanho, não bytes. A faixa continua escrita
  pela GPU: nada pousa na memória do jogo e nenhum lote de download ganha ou perde. Por isso o HT3 não depende de
  `download_lots`.
- **Na render, ao tocar:** toca a metade de buffers, com a cópia; **antes de qualquer trava** lê o tick em que gravou
  (`RecordingTick`, tipo gravação) e espera por `WaitTick` (motivo novo `handle table`: submete se o tick está aberto,
  espera o dispositivo sem teto). Lê a fatia pela vista (`BlockBytes` aponta para ela; o pacote não é escrito depois
  do post) e a solta (`FreeDeferred`) depois da metade de texturas. Não toca o cache de buffers.
- **Descarte:** pacote descartado sem tocar (parada da sessão) solta a fatia, contado.
- **Terceira regra.** Trava nova: nenhuma. Espera nova: a render espera a GPU no tick da cópia, ~28 leituras/s no FE a
  ~0,7 ms cada pela distância do produtor (10.156; ~20 ms/s, hipótese), em troca da parada da trás no corpo emprestado
  (~21 ms/s) e do `Finish` com as duas travas (~15 ms/s). Trabalho na trás: uma fatia e um comando destacado por draw
  admitido; sai o corpo emprestado.
- **Contadores:** admitidos; emprestados por motivo (registro, faixa partida, acima do teto, não postável); espera da
  render pelo tick (vezes, tempo); fatias soltas no descarte; "lida antes do tick", que tem de dar 0 (`IsFree` do tick
  antes de ler).
- **Mutantes:** os de 10.144 (esperar com trava; ler antes do tick; tocar o cache de buffers na render), e: gravar a
  cópia fora da metade de buffers do próprio draw; soltar a fatia antes da metade de texturas; admitir um registro.
- **Lacunas do codador** (para e relata): o pool de staging aceitar `FreeDeferred` pela render com o `Share` de hoje;
  a fatia precisar de invalidação do cache do hospedeiro antes da leitura (o download de hoje diz como); o ponto
  relativo do `download_table` no corpo emprestado contra a metade de buffers.
- **Medir:** um par `staged` contra `lend` no FE: `Finish` da trás, parada por `HandleTableGpuModified`, espera da
  render pelo tick, imagem. Sem ganho de quadro esperado; vira padrão sem custo medido e com imagem certa.

#### 4. DC4 em duas partes; a primeira não é liberada

- **DC4a, a cópia adiantada no segmento *depois*: não liberada.** Verificado: quem grava a cópia adiantada submete
  logo depois de soltar as travas, e o leitor só submete como recurso "nunca esperado" (`buffer_cache.h:571-575`).
  Gravada pela render no tick aberto dela, a cópia pediria uma submissão por dispatch (~2 mil/s no FE) ou um pedido de
  submissão do leitor à render (mecanismo novo). A opção A custa 1,6 ms/s de espera da trás (10.171): não vale o
  mecanismo agora. **Reabre se,** com o F1 e o FN2, o alcance da opção A for a maior espera da trás que restar.
- **DC4b, indireto, slot de lista, buffers de texel e página de lista:** vale o texto de 10.141. Censo do DC1: 0/s no
  FE; no Ocarina, indireto 378/s (95 sozinho) e página de lista 315/s (0 sozinha). Espera o par do DC3 depois do F1: se
  o DC3 seguir `off` pelo custo da metade da trás, o DC4b não tem o que abrir.

#### 5. UB2 e BW

- **UB2** segue esperando o censo do UB0, que nunca rodou; o censo entra na próxima rodada (uma partida de cada jogo
  com a chave).
- **BW: BW1 e BW2 vão ao codador.** O desenho (10.143) passou pelo revisor (10.146), com os deltas de 10.147 (BW-B1) e
  10.151 (consulta composta escrita no consumidor). O `.etl` põe o núcleo do jogo na cadeia do quadro, e `OnCPUWrite`
  segura a trava de buffers ~31 ms/s em ~160 mil tomadas no FE (10.158). BW1 e BW2 não mudam o que o jogo faz; o BW2
  dá o teto (escritas que tomariam e que pulariam) antes de qualquer `self` (`AGENTS.md` 4.2).
  - **`quiet` só com o índice de keeps por página** (`uniform_keep_index=page`, do UB1) ou sem keep
    (`uniform_keep_reuse=off`): é onde a consulta composta do BW-B1 (dono "buffers" quieto **e** nenhum keep na página)
    tem resposta. Com `sweep`, o padrão, só `clean` vale, dito no log.
  - **Retirada de 10.168, item 2.4:** o tipo de storage no livro não entra no BW, que não lê posição. Fica com o
    primeiro consumidor do ramo de buffers de `DecideExactFlush`, que não tem desenho.
  - **Terceira regra do BW1 e do BW2.** Trava nova: nenhuma (a trava de buffers ganha um tipo com ganchos na tomada e
    na soltura mais externas). Espera nova: nenhuma. Trabalho na trás: os ganchos com `locked` (um teste de modo por
    tomada, medido no BW2: `AGENTS.md` 5.10) e, em `verify`, a comparação. O BW3 põe a dobra na trás, a thread mais
    ocupada no `.etl`: a regra de parada de 10.156 fica como está.

#### 6. Para o codador, o revisor e o Windows

- **Codador, nesta ordem:** TEST-B1; BW1; BW2; FN2 e HT3 depois da leitura do revisor destes textos (uma rodada; o que
  ela trouxer entra como delta).
- **Revisor:** os textos do FN2 (item 2) e do HT3 (item 3), antes do código; o DC4 e o BW, para registro.
- **Windows:** (5) o par do DC3 depois do F1, como está; (6) o teto da leitura do jogo; (7) o censo do UB0; (8) dois
  pares `ledger` contra `sticky` no Ocarina.

### 10.177 Parecer dos desenhos (`10.168`, `10.172`, `10.176`) e diffs (`920f3f3..7bb688a`) sobre `7bb688a` (revisor, 2026-12-01)

**Veredito:**
- **Diffs `920f3f3..7bb688a`:** **`aprovados`** — U4 completo (`6c31a7c..9ac2ec5`, fecha `U4-B3` e `[D]` de `JoinImages`), DC3 + DC3-F1 (`48c82bb..14b8e93`, `c895364..d19ac2f`; fica `off` até o par pós-F1), SB2 + SB2-B2 (`384a544..da6e0b5`, fecha `SB2-B1`/`SB2-B2`), SB3 (`8b03b38..cc23429`), N2-F1 + regra RTTI no `msvc-check` (`245ebc4`, `e1424e5`), LR1 `batch` padrão (`6c86fe8`, apto ao `main` pelo A/B `10.173` e `.etl` `10.175`) e IU1 (`dcfb075`, `1e6352a`, `c4f1073`). Segue aberto o pré-existente `TEST-B1` (`render_pages.h`).
- **Desenhos e deltas:** delta DC3 (`10.168` item 2), contrato DC3-F2 (`10.172` item 2), DC4 split e BW1/BW2 (`10.176` itens 4–5) **`aprovados`**; delta `10.164` (`10.168` item 1: fecha `GR-B1..B5`, abre **`GR-B6`**), `FN2` (`10.176` item 2: **`FN2-B1`**) e `HT3` (`10.176` item 3: **`HT3-B1`**, **`HT3-B2`**) **`bloqueados`**. **[B] abertos:** `GR-B6`, `FN2-B1`, `HT3-B1`, `HT3-B2` (mais `TEST-B1`).

#### Bloqueantes `[B]` nos desenhos

- **[B] GR-B6 (`10.168` item 1):** Desarme de `raster_area` mistura `DAddr` com bitmap indexado por `VAddr`. Evidência: `GR-B1` indexa o bitmap por `VAddr`, mas `GR-B4` (3) (`10.168:6156-6158`) manda desarmar a área devolvida por `OnCPURead` (`memory.cpp:937-943`, `RasterizerDownloadArea` em `DAddr` de `texture_cache.h:1170-1171`). Indexar o mapa `VAddr` com `DAddr` desarma endereços errados e mantém a imagem armada. Fecha quando: especificar a tradução `DAddr → VAddr` via `ExtractCPUBacking` (`device_memory_manager.inc:727-741`), desarmando cada trecho contíguo de `VAddr` do processo.
- **[B] FN2-B1 (`10.176` item 2):** Corrida de dados destrutiva no `QueryCache` (`GuestStreamer::pending_sync` e `HasUnsyncedQueries`) com `R` executando `SignalFencePosted` → `CommitAsyncFlushes()`. Evidência: `FenceManager::CommitAsyncFlushes` (`fence_manager.h:512`) chama `query_cache.CommitAsyncFlushes()` → `NotifyWFI()` (`query_cache.h:723`) → `GuestStreamer::SyncWrites()` (`query_cache.h:76-111`), mutando `std::deque<size_t> pending_sync` e `slot_queries` sem trava; `GuestStreamer` é exclusivamente de `E` (`query_cache.h:91-93`, escrito em `PayloadOnEngine` e drenado em `TryPostWFI` com `wfi_guest_sync=carry`, já padrão no `dev`). Com `R` em `SignalFencePosted(p)` e `E` em `q > p`: data race/crash no `std::deque` e commit de reports de `q > p` em `p`; `HasUncommittedFlushes()` (`:767`) também percorre streamers sem trava. Fecha quando: tirar `GuestStreamer` do caminho de `R` em `SignalFencePosted` (ex.: `E` drena `TakePendingSync` e carrega os `SyncValues` no `PacketKind::Fence`, no molde do W1 `carry`, e `R` chama variante de `QueryCache::CommitAsyncFlushes`/`HasUncommittedFlushes` só nos streamers da render + valores carregados, provando que nenhum outro streamer é escrito por `E` sem catch-up).
- **[B] HT3-B1 (`10.176` item 3):** Cópia direta do `VkBuffer` na GPU descarta bytes `CpuModified` da tabela de handles. Evidência: `download_table` (`vk_graphics_pipeline.cpp:2096`) → `DownloadBufferMemory` (`buffer_cache.h:4787-4820`) baixa para a memória do convidado só `gpu_modified_ranges` e `prepare_buffer_table` (`:2125`) lê a união CPU+GPU de `ReadBlockUnsafe`. Copiar direto do `VkBuffer` ("achado sem criar", sem `SynchronizeBuffer`) e fazer `BlockBytes` ler a fatia inteira lê bytes velhos/lixo onde a tabela tem partes `CpuModified` ou fora de `gpu_modified_ranges`. Fecha quando: garantir equivalência de bytes — recusando admissão com páginas `CpuModified` (`IsRegionCpuModified`) ou cobertura parcial de `gpu_modified_ranges`, ou sincronizando o buffer antes da cópia na metade de buffers / mesclando `gpu_modified_ranges` sobre a memória do convidado.
- **[B] HT3-B2 (`10.176` item 3):** Vazamento permanente de staging `deferred` em draws recusados após `CaptureHandles` e gravação fora do `DrawCommandsScope`. Evidência: em `TryPostDraw` (`vk_rasterizer.cpp:3121-3144`), `CaptureHandles` roda antes de `ClassifyTwoStage(..., true)`, `CheckPostedMesh`, `samples_budget.TryReserveDraw`, `BeginPrepare()` e `ConfigureBufferHalf`; uma fatia `deferred` (`tick = UINT64_MAX`, ignorada por `TickFrame`/`ReleaseIdleBuffers`, `vk_staging_buffer_pool.h:69`) alocada na captura e não liberada em recusa posterior ou `HandleCapture::Clear()` vaza VRAM permanentemente. Fecha quando: mover alocação `deferred` + gravação da cópia para dentro da metade de buffers (após todas as recusas e dentro de `BeginPrepare()`, ou com RAII/`Clear()` chamando `FreeDeferred` em toda saída), dizer a posição relativa a `UpdateGraphicsBuffers` e exigir `StagingBufferPool::Invalidate(ref)` antes da leitura na render.

#### Deixas `[D]` e conferências

- **[D] GR-D5:** testar `read_trap_generation` através da espera de ~2 ms de `OnCPURead` falha quase sempre no Ocarina (~1.500 armas/s), forçando segunda ida a `GetFlushArea`. Alternativa: desarmar `v_address` e condicionar só o resto de `raster_area` à geração (ou checar antes da espera de GPU).
- **[D] GR-D6:** em `SparseLargeVector` (`sparse_large_vector.h:180`), não usar `ZeroRegion` (`std::memset` é UB em `std::atomic<u64>`); limpar com stores atômicos em `SetCurrentPageTable`/`Reset`, e em `cached=false`/`UnmapRegion` limpar bits depois de `PageTable::entries` sair de `RasterizerCachedMemory`.
- **[D] FN2-D1:** `BufferCache::HasUncommittedFlushes()` (`buffer_cache.h:1864`) retorna `true` para lotes em `q > p`, causando fence não-stubbed e `SubmitInPacket` extras; alternativa: `HasUncommittedFlushesAt(position)`.
- **[D] FN2-D2:** medir "postadas seguidas de alcance por escrita segurada" no par do DC3 para confirmar que os 3.377/s de `signal fence` somem em vez de só migrar para `memory invalidate`.
- **[D] HT3-D1 (lacunas verificadas):** `StagingBufferPool::FreeDeferred` (`vk_staging_buffer_pool.cpp:119`) já usa `guard.Lock()`; `Invalidate` (`:168`) é thread-safe e obrigatória antes de ler `mapped_span`; `download_table` roda no `PreStep` (`vk_graphics_pipeline.cpp:2580`); conferir thread-safety de `memory_allocator.CreateBuffer(..., MemoryUsage::Download)` sob `buffer_cache.mutex`.
- **[D] DC3F2-D1:** no memo `DC3-F2` (`10.172` item 2), usar a chave com `RetireEpoch()` de `NoteRenderTargets` (`vk_rasterizer.cpp:1252-1256`), não `LiveImagePages::Any` (`Any` testa se alguma página está viva, não todas).
- **[D] U4-D2:** `MacroRead` comparou 0/s nos dois jogos (`10.173`); `render_marks=ledger` aguarda os 2 pares extras no Ocarina (`10.176`). Ordem do tipo grudento `relaxed` (`page_ledger.h:120-144`) verificada sã.
- **[D] SB2-D1:** `ClearDownload` (`buffer_cache.h:1337`) subtrai `Download` e não `Early` (consistente com `early_pending` hoje, pois `RecordEarlyDownloads` caminha `gpu_modified_ranges`).
- **[D] IU1-D1:** em `TryPostedBufferOp` (`vk_rasterizer.cpp:7353-7356`), `!uploaded` (`WriteMemory`) ainda posta `PacketKind::BufferOp` vazio; se frequente, pular o post com `slot->cont.commands` vazio.
- **[D] Gargalos irmãos (`.etl` `10.175`):** `GPUBack` (758 ms/s) e núcleo do jogo (200 ms/s de anel seco) são os dois muros do FE; `GR-B6` + teto `10.164`, `BW1`/`BW2` e par `DC3-F1` (para decidir `DC3-F2` + `FN2`) têm retorno muito maior que `HT3`.
- **Fora do diff:** nada.

**Rodou:** leitura dos desenhos (`10.168`, `10.172`, `10.176`), diffs `920f3f3..7bb688a` e conferência direta dos contratos no código (harnesses/mutantes já registrados em `history/validation-log.md`). **Não rodou:** compilação Vulkan/MSVC e partidas no Windows.

### 10.178 Decisões sobre o parecer 10.177: os quatro [B] aceitos e fechados na forma que pedem (planejador, 2026-12-01; sobre `0e22be8f`)

Os quatro procedem (conferidos no código, abaixo). Cada um é fechado aqui na forma que o próprio [B] diz que fecha;
o revisor confere a fidelidade no diff, sem outra rodada de desenho (o 10.164 já gastou desenho e delta,
`roles/planner.md` 2). Os textos de 10.168 item 1 e de 10.176 itens 2 e 3 valem **com estes deltas**.

#### GR-B6, aceito: a área do desarme vem em endereço de dispositivo

Verificado: `current_area` sai de `OnCPURead` dentro de `ApplyOpOnPointer` (`memory.cpp:937-943`), em `DAddr`, e o
mapa de 10.168 é indexado por `VAddr`. **Delta:** o desarme da área devolvida caminha a faixa de dispositivo pelas
mesmas corridas que o armar já usa (`device_memory_manager.inc`, o laço de `ExtractCPUBacking` que chama
`MarkRegionReadTrap` por trecho contíguo de `VAddr` do processo): uma função irmã que desarma por trecho, sob
`read_trap_mutex`, com a condição de geração de GR-B4 (3). Página sem dono de CPU (`vpage == 0`) é pulada, como no
armar. Caso: área de dispositivo cujas páginas vêm de dois trechos de `VAddr` não contíguos; mutante: desarmar o
mapa com o `DAddr` direto.

- **[D] GR-D6, adotado:** o mapa não é limpo com `ZeroRegion` (`memset` em `std::atomic`); limpa-se com stores
  atômicos, e no descachear e no `UnmapRegion` os bits saem depois de a entrada da `PageTable` deixar
  `RasterizerCachedMemory`.
- **[D] GR-D5, fica medido:** o GR1 conta "desarme da área recusado pela geração". Se passar da metade dos desarmes no
  Ocarina, o desarme do resto da área muda de forma antes do GR2. O desarme da faixa lida (`v_address`) já é
  incondicional.
- **Retirada:** a nota "`texture_cache.h` (CRLF)" da lista de arquivos do GR1; o arquivo é LF (10.151).

#### FN2-B1, aceito: a render não toca o streamer do jogo

Verificado: `FenceManager::CommitAsyncFlushes` (`fence_manager.h:512`) chama `QueryCacheBase::CommitAsyncFlushes`,
que chama `NotifyWFI` → `GuestStreamer::SyncWrites` (`query_cache.h:76`), dono só da trás (`:91-93`), e percorre
todos os streamers em `HasUnsyncedQueries`. Também chama `rasterizer.SyncOperation`, que alcança a render.
**Delta** (a forma de recusa, não a de carregar: é a menor que tira o streamer do caminho da render, e o contador diz
se o carregar vale um pacote):
1. **Dono por streamer, primeiro commit do FN2.** Tabela com evidência (arquivo e linha de cada escritor): streamer da
   trás (escrito pela trás sem alcance: o do jogo e o `StubStreamer` derivado dele) ou da render (escrito só pela
   render, ou com ela parada). Streamer com escritores dos dois lados sem passagem: o codador para e relata.
2. **No post, a trás** exige seus streamers sem nada pendente (`HasPendingSync` e `HasUnsyncedQueries`, lidos por
   ela, que é a dona); senão alcança, motivo `guest queries`, contado.
3. **Na render**, `SignalFencePosted` usa variantes de `CommitAsyncFlushes` e `HasUncommittedFlushes` do cache de
   queries que visitam só os streamers da render. Pelo item 2, os da trás não têm nada até *p*. A variante não passa
   por `RasterizerVulkan::SyncOperation`: anexa a operação direto à lista, que é da render (FN1-B2).
4. **Caso:** a trás escreve um report `Payload` em *q* > *p* com a render cometendo *p*: a render não lê o streamer.
   **Mutante:** a variante visitar todos os streamers.
5. **Se** `guest queries` passar de um quarto das fences postáveis num jogo, o carregar (`TakePendingSync` no pacote,
   molde do W1 `carry`) vira pacote próprio.

- **[D] FN2-D1, adotado:** na render, `ShouldFlush` pergunta ao cache de buffers por lotes **até a posição** (uma
  consulta nova sobre o anel do SB2), para não criar fence não vazia nem submeter por lotes de *q* > *p*.
- **[D] FN2-D2, adotado:** a leitura do par do DC3 com `post` soma `signal fence` e `memory invalidate` antes de
  dizer que o alcance saiu.

#### HT3-B1, aceito: a render monta os bytes como o caminho emprestado

Verificado: `DownloadBufferMemory` (`buffer_cache.h:4787-4820`) baixa só `gpu_modified_ranges` para a memória do
jogo, e `prepare_buffer_table` lê a memória inteira. **Delta:** na captura, sob a trava que já toma, a trás anota as
subfaixas escritas pela GPU dentro da tabela (até 8; acima disso, empresta, contado) e a cópia leva só elas. Na
render, a vista é a memória do jogo lida da tabela (`ReadBlockUnsafe`, como o corpo emprestado lê) num rascunho da
render, com as subfaixas sobrepostas pelos bytes da fatia. Bytes de CPU, e os de fora das subfaixas, vêm da memória,
como hoje; o pacote não é escrito. Caso: tabela com parte escrita pela CPU depois da GPU. Mutante: ler a fatia
inteira como vista.

#### HT3-B2, aceito: a fatia nasce depois de toda recusa

Verificado: em `TryPostDraw` (`vk_rasterizer.cpp:3121-3144`) a captura vem antes da classificação, do orçamento de
amostras, de `BeginPrepare` e da metade de buffers, e uma fatia adiada (`tick` máximo) não é recolhida
(`vk_staging_buffer_pool.h:66-69`). **Delta:** a captura só anota as subfaixas (endereços). A fatia e a cópia nascem na
metade de buffers, depois de todas as recusas e dentro de `BeginPrepare`, **antes de `UpdateGraphicsBuffers`**:
no corpo emprestado o `download_table` é do pré-passo, que roda antes do lado de buffers (verificado:
`vk_graphics_pipeline.cpp:1958` pré-passo, `:2653` texturas, `:2780` buffers). Na render, `Invalidate(ref)` da fatia
antes de ler. Descarte e falha depois da fatia soltam a fatia (RAII), contado. Mutante: pedir a fatia na captura.

- **[D] HT3-D1, adotado:** `FreeDeferred` já toma a guarda do pool; o codador confere `CreateBuffer` de download sob
  a trava de buffers (lacuna dele).

#### As outras deixas

- **DC3F2-D1, adotado no contrato do DC3-F2:** a chave usa `RetireEpoch()`, como `NoteRenderTargets`, não
  `LiveImagePages::Any`.
- **U4-D2:** já é o que 10.176 pede (dois pares no Ocarina); a ressalva do macro fica declarada no commit do padrão.
- **SB2-D1:** sem ação; `ClearDownload` tira só `Download` e é coerente com `early_pending` hoje.
- **IU1-D1:** fica; se o par do IU1 mostrar pacotes `BufferOp` vazios em número, pular o post vira mecânico.
- **Gargalos irmãos, adotado como ordem:** GR1, BW1 e BW2 à frente do FN2; o HT3 por último.

**Para o codador, nesta ordem:** TEST-B1; GR1 (10.164 com 10.168 item 1 e este GR-B6); BW1; BW2; FN2 (10.176 item 2
com FN2-B1); HT3 (10.176 item 3 com HT3-B1 e HT3-B2). O revisor confere os deltas no diff de cada um.

### 10.179 Relato: TEST-B1 e FN2, a fence postada (codador, 2026-12-02; `100bfa0..0928916`)

```text
Item: TEST-B1. Commits: `100bfa0..302cdf2` (2 commits). Relato: `critical-path-study.md` 10.179.
Harnesses: tests.exe (MSVC Release, RX 9070 XT): suíte inteira 2339 casos, 2330 passam, 6 falham (as mesmas antes e depois do FN2), 3 `[!shouldfail]`; `[page-ledger]` e a publicação passam.
Mutações: nenhuma (sem teste novo; renomeação e guarda de compilação).
msvc-check: `100bfa0..0928916`, 22 arquivos, 21 checados; 0 achados fora de `fence_manager_deferred.cpp`; nele 47, artefato (compilado sem os stubs do harness; antes do FN2 já dava 256 com `--all-lines`).
Não compilou na nuvem: nenhum.
Só o Windows confirma: nada (rodou no Windows).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: o C4459 sai no teste (`gpu_written_pages.cpp`, `kPage`), não no header: `page_ledger.h` também tem locais `page`; o caso GLSL de `native_interpolation.cpp` só compila com `ENABLE_OPENGL` (o link quebrava com o OpenGL desligado).
Parei por: fim da entrega.
```

- **As 6 falhas da suíte não são do TEST-B1 nem do FN2** (verificado: as mesmas antes do FN2): quatro de
  `[session-lifecycle]` (`session_lifecycle.cpp:1118`, `:1150`, `:1245`, `:1795`, ordem `gpu-unmap 40` contra `unmap 1`,
  determinísticas no MSVC), `CoreTiming[BasicOrder]` (`core_timing.cpp:79`) e `MemoryTracker quiet pages`
  (`memory_tracker.cpp:1166`); as duas últimas passam sozinhas e dependem da ordem. Ficam para o planejador.

```text
Item: FN2 (10.176 item 2, com FN2-B1 e FN2-D1 de 10.178). Commits: `302cdf2..0928916` (7 commits). Relato: `critical-path-study.md` 10.179.
Harnesses: tests.exe MSVC `[fn2],[fn1],[render-view],[policy-pure],[page-ledger]`: 370 casos / 707.819 asserções; fence (query-publication-harness/fence.sh): 38 casos / 437 asserções em O2, ASan+UBSan e TSan, ordem declarada e seeds 11 e 12; render_view.cpp no g++ -O1 -Werror: 123 casos / 700.327 asserções; policy-harness (mutantes): 189 casos isolados na base.
Mutações: 31 de 31 derrubadas por asserção (fence 10, render_view 16, política 5); controle 0 em cada executor.
msvc-check: `100bfa0..0928916`, 22 arquivos, 21 checados; 0 achados fora de `fence_manager_deferred.cpp`; nele 47, artefato (compilado sem os stubs do harness; antes do FN2 já dava 256 com `--all-lines`).
Não compilou na nuvem: nenhum (MSVC desta máquina: `tests`, `video_core` e `vibeden-cli`).
Só o Windows confirma: o jogo com `post`: o par do DC3 repetido com `post` e `download_lots=positional`, e um par `post` contra `on` no FE (10.176 item 2, "Medir").
Custo esperado: no padrão `off`, um teste de modo em `SignalSyncPoint`, `SignalReference` e `ReleaseFences`, e a fence enfileirada dentro de pacote tocado vira `SubmitInPacket` (o mesmo `Flush` e um contador relaxado). Com `post`, o corpo da fence passa para a render: a medida falta.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Tabela de dono (FN2-B1 item 1, verificado):** nenhum streamer com escritores dos dois lados sem passagem; da trás o
  `GuestStreamer` (`Payload`) e o `StubStreamer` (conservador: hoje só é escrito depois de alcançar); da render samples,
  TFB (`EndRenderPass` fecha o contador onde grava) e primitives. Evidência por streamer em `streamer_owner.h`.
- **Lacuna:** `last_coalesced_fence` virou atômico (ticks do `steady_clock`): a trás o escreve no post, a render no corpo.
- **Lacuna:** `CommitRenderAsyncFlushes` recebe ponteiro de função e contexto, não um template: as unidades do gerenciador
  de fences não veem as definições de `query_cache.h` (LNK2019 com o template).
- **Lacuna:** o motivo `fence` do `SubmitInPacket` conta também as fences que a render já enfileirava dentro de pacote
  (report de samples com fence atrasada): o mesmo `Flush`, agora contado.
- **Lacuna:** sem lotes posicionais, `post` age como `on` (dito em `[PostedFence]`), mas a linha `Fence post` mostra
  `posted_fence=post` com a parte `posted` zerada: o cabeçalho lê a política, não o modo efetivo.
- **Lacuna:** o mutante "a variante visitar todos os streamers" (FN2-B1 item 4) não tem harness: `query_cache.h` só
  compila com o runtime. O caso equivalente roda no gerenciador (`fn2-posted-commits-all-queries` e
  `fn2-posted-asks-all-queries`, mortos), com um cache falso que separa os dois lados.
- **Mutantes antigos que o FN2 quebrou e foram consertados:** `fn1-take-keeps-skipped`, `fn1-mode-values-swapped`,
  `b2-packet-bufferop-merged` (render_view), `fn1b2-wait-fence-checks-again` (fence) e `pf-enum-order-swapped`
  (política); todos mortos de novo. Já estavam quebrados antes, e seguem: 27 padrões de `render-view-mutants.py` (os
  `b1-`, `l41-`, `take-keeps-compared`, entre outros) e `in-flight-thread-pop-not-counted` da fence.
- **Teste no jogo não rodou:** nesta máquina o renderizador Vulkan não sobe (`VK_ERROR_UNKNOWN` no construtor do
  `RendererVulkan`) com o `vibeden-cli`, com o `vibeden.exe` desta faixa e com o `vibeden.exe` instalado de outra
  build (`949b82f`), que abria jogo antes; o `vulkaninfo` vê a RX 9070 XT. Estado do driver, não do FN2: fica para o
  Windows (`windows-pending.md`, FN2).

### 10.180 Relato: o pacote Fence aplica a atualização da render (codador, 2026-12-02; `b25a4460..4f073e52`)

- **[B] verificado e corrigido.** `TryPostFence` chama `EndPostedPacket`; `ViewFeed::Fill` consome as escritas de registradores,
  adianta `sent_stages` e move os bits de sujeira. `PlayOutsideDraw` excluía Fence de `ApplyViewUpdate`, deixando o draw seguinte
  com registradores, bindings e bits velhos. O caso fence → draw reproduz os três efeitos ao reintroduzir a exclusão.
- **TEST-B1:** a guarda do caso GLSL segue a condição de `shader_recompiler/CMakeLists.txt`; a suíte MSVC de 10.179
  ainda registra seis falhas anteriores ao lote. Os testes puros de páginas e de dono dos streamers passaram aqui.

```text
Item: FN2, delta da vista da render. Commit: 4f073e52.
Harnesses: render-view 124 casos / 700.335 asserções em -O1; fence 38 / 437 em O2, ASan+UBSan e TSan, três ordens; páginas e donos dos streamers 14 / 288.363 em O2.
Mutações: fn2-fence-drops-view-update derrubada por asserção, controle 0/124.
msvc-check: 3 arquivos, 0 achados.
Não compilou na nuvem: vk_rasterizer.cpp no build integrado; checagem de sintaxe rodou.
Só o Windows confirma: o build integrado, a imagem e os pares do FN2.
Custo esperado: aplicar a atualização já preenchida em cada fence postada.
Lacunas locais decididas: a regra de quais pacotes carregam atualização fica em PacketCarriesViewUpdate.
Parei por: fim do delta.
```

### 10.181 Relato: HT1 e HT2 retirados; HT3 aguarda ordem dos bytes (codador, 2026-12-02; `4f073e52..6e3efda5`)

- **[B] do desenho de `staged`, verificado no código e reproduzido em sonda.** 10.178 manda a render reler os bytes
  do convidado depois do post e sobrepor só as subfaixas da GPU. `TryPayloadQueryOnEngine` pode executar o
  `CounterReportAt` seguinte na trás. `DecidePayloadOnEngine` protege imagens, pools, alvos e reports, mas não a faixa de
  uma tabela de handles. `CounterReportAt` publica o payload diretamente na memória. Assim um report posterior pode
  substituir uma palavra fora das subfaixas copiadas antes de a render preparar a tabela do draw anterior.
  Na sonda com a decisão real e uma tabela de duas palavras, a parte da GPU deu 30 nos dois caminhos e a outra deu
  20 em `lend` e 40 na vista do desenho. Sem ocorrência em jogo verificada.
- **Contrato pendente:** definir o ponto dos bytes complementares e da tradução do draw. Capturar os bytes
  do convidado antes do post ou proteger a faixa até a render consumi-la são dois caminhos com custos distintos.
  `handle_table_read=lend` segue selecionável; `verify` saiu com o primeiro commit
  pedido em 10.176 e `staged` continua rejeitado.
- **HT3-D1:** em `render_thread=on`, o VMA mantém sua sincronização interna (`vulkan_device.cpp`);
  `StagingBufferPool::FreeDeferred` usa a guarda do pool. A leitura deve invalidar a fatia, como `ReadDownload`.

```text
Item: HT3, retirada de HT1/HT2. Commit: 6e3efda5.
Harnesses: policy 187 casos / 3.988 asserções e cenários isolados; gpu-written-lists 104 puros / 63.098.067 e 25 hooks / 584.870; O2 e ASan+UBSan, três ordens.
Mutações: quatro htr-* derrubadas por asserção, controle 0/189.
msvc-check: 10 arquivos, 0 achados no lote todo desta sessão.
Não compilou na nuvem: os templates/arquivos Vulkan no build integrado.
Só o Windows confirma: a partida com lend sem a instrumentação retirada.
Custo esperado: saem a travessia para registrar tabelas no diagnóstico e os contadores removidos.
Lacunas locais decididas: lend segue no registro até staged.
Parei por: lacuna de contrato na ordem da leitura do convidado, acima.
```

### 10.182 Relato: checagem das sondas e janela do harness (codador, 2026-12-02; `6e3efda5..ee90f0cf`)

- `stats-sites --check` tinha os mesmos sete problemas em `b25a4460` e após o delta FN2/HT3. A linha `Fence rewrites`
  é de nível médio e sem alarme; os contadores de contexto do alarme de `Download lots` entram no inventário básico.
- O harness de estatísticas falhou uma vez em ASan (semente 11), no arredondamento de `Finish`: o relógio real
  incluía o tempo dos passos do teste além dos dez segundos. As janelas de teste usam agora timestamps fixos;
  a abertura e o teste da duração mínima ainda passam pelo `Report` público.
- **Verificação:** back-stats, 49 casos e 1.306 asserções x6 (O2 e ASan+UBSan, três ordens); stats-sites, 138 sondas
  básicas, 0 problemas e 9 testes; msvc-check, 10 arquivos e 0 achados (lote). Sem build integrado ou partidas.

### 10.183 Parecer: entregas `0e22be8..c47fcdb` aprovadas; desenho de contrato para HT3 (`10.181`) (revisor, 2026-12-02)

#### 1. Parecer dos diffs (`0e22be8..c47fcdb`)

- **Estado:** **aprovado** (sem `[B]` em nenhum diff da faixa). Todos os bloqueios de `10.165` (`GR-B1..B5`) e `10.177`
  (`GR-B6`, `FN2-B1`) foram fechados no código; a parada do codador em `10.181` (HT3) é **confirmada**.
- **GR1 (`bf535d4..f873a5e`, `guest_read_protection=blanket|owner|verify`, padrão `blanket`):** aprovado.
  `ReadTrapPages` (`read_trap_pages.h`) usa `SparseLargeVector<std::atomic<u64>>` (fecha `GR-D6`); mutações sob
  `read_trap_mutex`, só `ReadTrapArmed` sem trava (`GR-B2`); os 5 chamadores unificados em `HandleRasterizerDownload`
  (`memory.cpp`, `GR-B3`); `ArmImageReadTraps` (`texture_cache.h`) trata `Sparse` e pula `cpu_addr >= ~(1ULL << 40)`
  (`GR-B4`); `VerifyRead` captura `armed_before` e `generation` antes do desarme (`GR-B5`) e `DisarmReadTrapArea`
  caminha os trechos de `VAddr` via `ExtractCPUBacking` condicionados à geração (`GR-B6`, `grp_area_refused` de `GR-D5`).
  - **[D] GR1-D1:** `ClearReadTrapPages` e `DisarmReadTrapArea` só rodam em `verify` hoje; ligar ambos para `owner`
    quando o GR2 entrar.
- **BW1 + BW2 (`6fc7c34..fe93974`, `cpu_write_buffer_notice=locked|verify`, padrão `locked`):** aprovado.
  `BufferWriteStates` (`buffer_write_states.h`, 1 MiB, 2 bits/página, `seq_cst`) só aloca em `verify` no Vulkan;
  `quiet` condicionado a `uniform_keep_index=page` ou `uniform_keep_reuse=off` (`BW-B1`).
  - **[D] BW-D1:** `BufferCacheMutex` (`buffer_cache_mutex.h`) adiciona 1 teste de ponteiro nulo por lock/unlock no
    padrão `locked` (`AGENTS.md` 5.10); conferir na partida normal do Windows que não mexeu no orçamento.
- **TEST-B1 (`d6986ea`, `302cdf2`):** aprovado. `page` → `kPage` (`C4459`) e guarda `ENABLE_OPENGL` no caso GLSL
  centroid. `tests.exe` rodou no Windows (`10.179`, 2330/2339; 6 falhas pré-existentes ficam para triagem no backlog).
- **FN2 (`044a7cc..0928916` + `4f073e5`, `posted_fence=post`, padrão `off`):** aprovado.
  `streamer_owner.h` separa `Back` vs `Render` (`FN2-B1`); `TryPostFence` exige `BackStreamersQuiet()` na trás e
  reseta o estado coalescido antes de `EndPostedPacket`; `SignalFencePosted` (`fence_manager.h`) usa
  `HasUncommittedFlushesAtSeat` (`buffer_cache.h`, `FN2-D1`) e `CommitAsyncFlushesPosted` só dos streamers da render.
  `4f073e5` fechou o bug real em `PlayOutsideDraw` via `PacketCarriesViewUpdate`.
  - **[D] FN2-D3:** no par `DC3+FN2` no Windows, ler `signal fence + memory invalidate` somados (`FN2-D2`), pois
    `SubmitInPacket(Reason::Fence)` redistribui parte do custo.
- **HT3 retirada (`6e3efda`) e parada (`10.181`):** retirada de HT1/HT2 aprovada; parada confirmada (ver §2).
- **AMD / QCW (`f202e81`, `09210ad`, `24a5826`, `7b3e333`, `949b82f`, `c097ae7`) e stats/harnesses (`93038f7`,
  `574cdc3`, `df5cb28`, `ee90f0c`):** aprovados. `09210ad` (sem occlusion query em Clear diferido), `7b3e333` (CAS loop
  SPIR-V sem releitura + f16x2 U32 + bump de `translation_revision.h` + teste), `c097ae7` (`query_copy_wait=auto|wait|last`
  em `vk_query_cache.cpp` e `sample_segments.h`, com log `[QueryCopyWait]`, contadores em `BackStats` e barreira
  `TRANSFER -> TRANSFER`).
  - **[D] QCW-D1:** o teste `amd` em `auto` cobre `AMD_PROPRIETARY` e `AMD_OPEN_SOURCE`, não `MESA_RADV` (ok para
    Windows; lembrar se testar RADV no Linux).

#### 2. Desenho proposto para destravar HT3 (`staged`, fecha `10.181` e `PD2-E4e-B1`)

O bloqueio de `10.181` nasce porque `10.178` (`HT3-B1`) deixou a render chamar `ReadBlockUnsafe(base, ...)` depois do
post. Além de permitir que um `TryPayloadQueryOnEngine` → `CounterReportAt` posterior na trás sobrescreva a palavra
CPU antes da render tocar o draw (reproduzido na sonda de `10.181`: 20 em `lend` vs 40 em `staged`), ler `GPUVAddr base`
na render também quebra `PD2-E4e-B1` (sem checagem de `CommandMapGeneration` se houver `MemoryMap`/`Unmap` entre o post
e o play).

**Delta de contrato (para o planejador confirmar e liberar, mantendo HT3 por último na fila):**
1. **Na trás, em `GraphicsPipeline::CaptureHandles` (`vk_graphics_pipeline.cpp:752-773`), dentro do mesmo
   `RV::CaptureCleanRange(map_generation, ...)`:** sob `handle_table_read=staged`, quando a tabela de buffer
   `[base, base + span)` tem escrita de GPU e `span <= 64 KiB` (acima disso → `lend`, contado):
   - sob `buffer_cache.mutex` (a trava que já toma), recolhe as subfaixas GPU-modificadas dentro de `[base, base + span)`
     como `(table_offset, device_addr, size)` (até 8 subfaixas; > 8 → `lend`, contado; trecho não mapeado →
     `HandleTables`);
   - **copia os bytes complementares da CPU `[base, base + span)` para `BlockCapture` (`AllocateBlockBytes` +
     `ReadBlockUnsafe`) na própria trás**, sob a mesma `map_generation`, e anota as subfaixas no bloco — **sem alocar
     fatia de staging aqui** (`HT3-B2` intacto).
   - `index_program != ~0U` (`single_record`, `:634-710`) continua `lend` quando modificado por GPU (fora do escopo do
     HT3; as ~28/s do FE são tabelas de buffer).
2. **Na trás, em `TryPostDraw` (`vk_rasterizer.cpp`), dentro de `BeginPrepare` após todas as recusas e antes de
   `UpdateGraphicsBuffers` (`HT3-B2`):** se `HandleCapture` tiver subfaixas staged, aloca **uma** fatia de download
   (`StagingBufferRef`, soma das subfaixas ≤ 64 KiB), grava `vkCmdCopyBuffer` de cada `(device_addr, size)` para a
   fatia (mesma consulta do `BufferCache` sem esperar a GPU nem escrever na memória do convidado) e anexa a fatia ao
   pacote com soltura RAII em caso de descarte ou falha.
3. **Na render, em `prepare_buffer_table` (`vk_graphics_pipeline.cpp:2080`):** a render **nunca** chama
   `memory.ReadBlockUnsafe` em `GPUVAddr base`. Parte do `BlockCapture` já capturado no tempo *p*; se houver subfaixas
   staged, chama `Invalidate(slice)` (`HT3-D1`), copia `BlockCapture` para `buffer_texture_bytes` e sobrepõe cada
   `(table_offset, slice_offset, size)` a partir de `slice.mapped_span`.
4. **Custo e invariante:** `ReadBlockUnsafe` de ≤ 64 KiB ~28/s no FE (< 0,1 ms/s na trás); zera qualquer corrida com
   `CounterReportAt` ou `MemoryMap`/`Unmap` em *q* > *p* sem precisar guardar páginas de tabela em
   `DecidePayloadOnEngine`.
5. **Casos e mutantes:** (a) caso `10.181`: tabela de 2 palavras (GPU=30, CPU=20) + `CounterReportAt` escrevendo 40 na
   palavra CPU antes da render → `staged` lê `(30, 20)` igual a `lend`; mutante: ler `ReadBlockUnsafe` na render;
   (b) caso `HT3-B1`: escrita CPU após GPU em parte da tabela; mutante: ler fatia inteira sem sobrepor subfaixas;
   (c) caso `HT3-B2`: draw recusado após captura não aloca fatia, descarte pós-alocação libera via RAII; mutante:
   alocar fatia na captura.
6. **Ordem:** mantém HT3 por último na fila (ganho estimado ~0 ms em `10.176`), atrás das rodadas Windows que
   destravam `DC3`/`FN2`, `GR2`, `BW3` e `UB1`.

**Rodou:** leitura dos diffs `0e22be8..c47fcdb` e conferência direta dos contratos no código (`memory.cpp`,
`read_trap_pages.h`, `buffer_cache_mutex.h`, `buffer_write_states.h`, `streamer_owner.h`, `fence_manager.h`,
`vk_rasterizer.cpp`, `vk_graphics_pipeline.cpp`, `vk_query_cache.cpp`, `sample_segments.h`). **Não rodou:** compilação
Vulkan/MSVC e partidas no Windows.

### 10.184 Relato do testador: conferência da entrega de 10.175 e refeitas do `.etl` do FE e do par U4 no Ocarina (`3a62ddaa`, 2026-12-03)
- **Estado:** medido. Logs `77734cf` (`2026-12-03/vibeden-logs-20261203-073114.zip`, com `h4-map.txt` e `h4-01-etl-ledger-fe-3a62dda.txt`); o `.etl` (501 MB) fica em `E:\EmuRoms\Emuladores\Vibeden\etl\h4-01-etl.etl`.
- **Conferência de `dc7e55f` (10.175):** o zip tem os 14 logs das partidas, o mapa e o ledger; cada log tem o `quit` e a política do braço no `[Policy]` (`EDEN_POLICY` nos braços, padrão nos controles); as partidas do FE chegam à praça entre 32,5 e 32,8 s de log; as telas finais estão certas. Suspeitas, refeitas aqui: (1) a partida do `.etl`, cujo `fe_arm.py` falhou (perfil `play` sem relatório de estatística, jogo deixado aberto); (2) o par U4 do Ocarina, um par só, com a partida `ledger` destoante (33,5 ms, 68/min).
- **Contaminação pela interface:** o usuário jogou pela interface entre as duas rodadas (`fa8f6f1`, 55 partidas `play`), e a interface grava o `qt-config.ini` ao fechar. O bloco `LogSettings` (179 linhas) é igual entre 10.175 e esta rodada, nos dois jogos, e os patches carregados também. Só o cache de pipelines cresceu (FE 473 → 842 entradas; Ocarina 824 → 837), o que a 1ª partida descartada já cobre. Os braços de um par rodam no mesmo executável; o build mudou de `0a4f58f1` para `3a62ddaa` (o instalado; não recompilei o antigo).
- **`.etl` refeito** com o perfil `base` (o mínimo de estatística para o `fe_arm.py` achar a praça), 12,2 s dentro da janela parada. Repete a captura de 10.175 (ms/s, esta contra aquela): frente na CPU 386 contra 409; trás na CPU 748 contra 758; anel seco 207 contra 200; a frente espera o `CPUCore_3` 168 contra 166 e o `CPUCore_0` 51 contra 44; a trás acordada por núcleos do jogo ~14 contra ~13; a render espera a trás 329 contra 319. As conclusões de 10.175 ficam de pé.
- **U4 `render_marks=ledger` contra `sticky` no Ocarina, dois pares alternados:**

| Partida | Braço | Média | `>40 ms/min` | `1% low` |
| --- | --- | --- | --- | --- |
| 03 | `ledger` | 31,1 ms | 21 | 20,5 |
| 04 | `sticky` | 31,0 ms | 12 | 23,9 |
| 05 | `ledger` | 32,3 ms | 101 | 19,7 |
| 06 | `sticky` | 31,7 ms | 34 | 18,3 |

  - **Leitura:** a média não distingue (diferença de 0,1 e 0,6 ms; o aquecimento deu 32,4). A cauda sai pior no `ledger` nos dois pares e no de 10.175: 21 contra 12, 101 contra 34, 68 contra 36 por minuto acima de 40 ms. Hipótese, três pares e ruído grande: o `ledger` piora a cauda do Ocarina. Linha `Render marks` no `ledger`: esperas inteiras e limitadas 0/s, ~646 mil/s correm adiante. Imagem certa nas quatro.
- **Falha do testador nesta rodada:** a 1ª tentativa da partida 03 não abriu o jogo (o script reusou a variável da política como PID; o `vibeden.ps1` recusou a chave); refeita. Nenhuma outra partida foi afetada.

### 10.185 Análise das 41 partidas de `fa8f6f1` (`3a62dda`, 2026-12-02) e de `10.184`; decisões e deltas `FN2-F1`, `GR1-F1`, `BW-F1` e `UB2` (planejador, 2026-12-03)

O commit `fa8f6f1` no branch `logs` traz, além de 14 partidas `Pai_play` da frente de UI (`2026-12-01`), **41 partidas `Release` em `3a62dda`** (`2026-12-02 22:08` a `2026-12-03 00:06`, RTX 5060 Ti, 30 com CSV). Medição abaixo por `tools/perf-report/perf_report.py` na janela estacionária da cena (`end-36..end-2` no Ocarina embaixo da sacada, `draws/f ≈ 2.630`; `end-36..end-4` no FE na praça, `draws/f ≈ 3.740`), evitando o aquecimento de ~15 s que entrou em `end-61..end-1` nas partidas do Ocarina.

#### 1. Leitura dos 12 experimentos (`fa8f6f1` + `10.184`, grau: medido)

| Item | Partidas (`fa8f6f1`) | Resultado medido (janela estacionária) | Diagnóstico e decisão |
| --- | --- | --- | --- |
| **Teto leitura do jogo (`10.164`)** | Ocarina `#11`–`#14` (`RF=false/true/false/true`) | `RF=false`: **31,6 / 31,0 ms** (par 2: 12/min >40ms, 1% low 24,7) vs `RF=true`: **35,6 / 32,0 ms** (par 2: 18/min, 24,2). `core 0 slow reads`: **1,47–1,51M/s → 10–12k/s** (125× menos); `Cache locks: other`: **356–362 → 72,7 ms/s (−285 ms/s)** | **Alavanca real confirmada (~1 ms + −285 ms/s de trava no Ocarina).** Sobe `GR1-F1` → `GR2` ao topo. |
| **GR1 (`guest_read_protection=verify`)** | Ocarina `#15`, FE `#16` (corredor, 1.111 draws/f) | **`verify disagree` não é 0:** Ocarina 10–15/janela (`buffer`), FE 64+ na sessão (`buffer`); `image`: 0 (`by images 0/s`, `found image 0/s`, `disagree image 0`: render targets fora de `RasterizerCachedMemory` na CPU) | **Bug real de contrato/corrida** em `memory.cpp:1123` (`DisarmReadTraps` antes de `OnCPURead`). Não descarta: **delta `GR1-F1`** (§3.2). |
| **BW1+BW2 (`cpu_write_buffer_notice=verify`, `uniform_keep_index=page`)** | FE `#30` (refeita de `#17`) | **`disagree=0` em 1.010.965 escritas!** **`would_take=662.807` (65,6%) + `would_skip=1.513` (0,15%) = 65,8% das escritas do FE pulam `buffer_cache.mutex`!** `Uniform keep index (page)`: 280k/s perguntas, 264k/s sem keep, 0 swept. Mas `verify` custou +21 ms (56,3 vs 35,2 ms): `pages classified=1.082.338.863`, `revoked=1.082.304.646`, `release_time=11,65 s` | **Mina de ouro (65,8% sem trava, 0 desacordos); custo é 1 bug** em `word_manager.h:325` (`RevokeWriteStates` em buffers `Clean` antes de `if (!cpu_hint)`). Não descarta: **delta `BW-F1`** (§3.3). |
| **UB0 (`EDEN_UNIFORM_CENSUS=1`)** | FE `#31` (refeita de `#18`), Ocarina `#19` | **FE (21,1 s):** `BindHostStageBuffers` = **116 ms/s** (`uniform 87`, `storage 24`, `texture 4,7`); `copy=3,92M` (2,20 GB), `keep=3,63M`; `keeps ended`: `new_binding=1,80M`, `epoch=1,54M`, `write=470k` (88% sem escrita). **Ocarina (19,4 s):** **124 ms/s** (`uniform 90`, `storage 31`, `texture 3,9`); `copy=7,13M` (3,99 GB), `keep=1,29M` (15% hit); `keeps ended`: **`epoch=4,16M`, `new_binding=2,78M`, `write=132k` (98% sem escrita!)** | **Maior fatia da `GPUBack` nos dois jogos (~90 ms/s)!** Desenho **UB2** (§3.4) e retirada da chave temporária `EDEN_UNIFORM_CENSUS`. |
| **DC3 + DC3-F1 (`posted_dispatch=on` vs `compute_sides=split`)** | FE `#2`–`#5` (2 pares; `#1` cache frio) | **DC3-F1 funcionou:** `BaseLayer` **1.691 → 0**; `compute` na trás **22,7% → 6,9–7,2%** (vs 6,5–6,7%). Quadro: **37,0 / 36,2 ms** (227 / 176/min) vs **35,3 / 35,2 ms** (53 / 26/min; +1,3 ms) por 3 custos medidos: `written images marked` **778–802k páginas/s = 8,35 ms/s**; `signal fence` catch-up **198 → 3.965/s (6,5 ms/s)**; `early downloads` **1.914/s (1,5 ms/s)** | **Não descarta:** acionou exatamente o gatilho de **DC3-F2** (aprovado em `10.177` + `DC3F2-D1`) e de **FN2-F1**. Liberar **DC3-F2** já ao codador! |
| **FN2 (`posted_fence=post,download_lots=positional`)** | FE `#6`–`#9` (4 tentativas, com e sem DC3) | **Deadlock 100% reproduzível** nos quadros #3–#6 (`[SyncOps] VSyncThread waited 2000 ms for sync operation 3/6`, 0 exceções) | **Bug de contrato verificado** em `vk_rasterizer.cpp:6767` + `syncpoint_manager.cpp:81-87` + `gpu.cpp:614` (`IncrementGuest` dispara `Composite` na `E` segurando `guard`). **Delta `FN2-F1`** (§3.1). |
| **U4 (`render_marks=ledger` vs `sticky`)** | Ocarina `#20`–`#23` (2 pares) + `10.184` (2 pares) | Na janela estacionária (`end-36..end-2`): `#20/#21` **31,4 (11/min, 24,6)** vs **31,7 (14/min, 24,3)**; `#22/#23` **31,9 (14/min)** vs **31,5 (16/min)**; `10.184` par 1 **31,0 (4/min)** vs **30,9 (7/min)**; par 2 `072800` teve `sd=14,2%` transitório em `t=79..83s` (`guard waits=0/s`). FE neutro (`10.175`); `verify=0` (`10.173`) | **Liberado para padrão (`render_marks=ledger`)** em commit próprio: 3/4 pares estáveis empatados ou melhores que `sticky`; unifica o livro G2. |
| **SB2 (`download_lots=positional`) & SB3 (`submit_in_packet=on`)** | `#36`–`#39` (Ocarina e FE) | **SB2:** Ocarina 31,8 ms (23/min), FE 35,1 ms (41/min); `slot refusals=0`, `played lots left=0`, `Fence rewrites` 0. **SB3:** Ocarina 32,2 ms (16/min), FE 35,5 ms (56/min); `recording ticks past open tick=0` | **Fundações validadas limpas no Windows**, neutras e com 0 falhas de invariante. Ficam prontas para `FN2-F1` e `HT3`. |
| **QCW (`query_copy_wait=last` NVIDIA)** | Ocarina `#24,#25,#28`; FE `#32,#33,#34` | **0 mismatches em 37.601 checkpoints** (`#28` Ocarina: 28.409, `cpu!=gpu=0`; `#34` FE: 9.192, `cpu!=gpu=0`). Ocarina 31,6 vs 31,9 ms (`−0,3 ms`, 829 cópias/s sem espera); FE 35,0 vs 35,3 ms (`−0,3 ms`, 106/s) | **Validado na RTX 5060 Ti.** Resta confirmar FE na AMD antes de decidir `auto` global (ou `last` em NVIDIA+AMD). |
| **FN1 (`posted_fence=on`)** | FE `#35` (refeita de `#10`) | 34,9 ms (32/min, 23,2 FPS), `ReleaseFences(false) skipped=201/s`, `owner_outside=0` | Validado limpo (englobado por `FN2-F1`). |
| **IU1 (`posted_buffer_ops=on,render_marks=ledger`)** | Ocarina `#40` vs `#41` | `posted=359/s (inline 329/s)`, `replayed early=0/s`. `blit or copy` catch-up caiu **217 → 29/s (10,7 → 1,4 ms/s)**, mas `dispatch compute` subiu **2 → 99/s (0,3 → 8,3 ms/s)**; 34,1 vs 32,8 ms (+1,3 ms) | **Gargalo irmão exposto:** sem `DC3`, o dispatch seguinte herda o catch-up do inline upload. Fica `off` até `DC3+DC3-F2+FN2-F1` (avaliar `IU1-D1` junto). |
| **E1 (`[SessionLifecycle]`) e `BW-D1`** | 30/30 partidas com CSV | 30/30 `violations=0`, `null_accesses=0`, `deferred_unmaps=0`, `dropped_unmaps=0` (`refused_remaps=0` em 28/30; 4 em `#16`, 1 em `#38`). Padrão `locked` (`#25`, `#33`) neutro frente a `0a4f58f1` | E1 e `BW-D1` conferidos nas partidas normais. |

#### 2. Fechamentos imediatos (sem esperar nova rodada de desenho)

- **`DC3-F2` (aprovado em `10.177`, `DC3F2-D1` adotado em `10.178`):** gatilho disparado em `#2`/`#4` (`marking=8,35 ms/s`, 800k páginas/s). **Liberado ao codador (#1 da fila).**
- **`U4` (`render_marks=ledger` padrão):** `verify=0` nos dois jogos (`10.173`) e A/B estável medido (`10.175`, `fa8f6f1`, `10.184`). **Liberado ao codador (#2 da fila, commit próprio de padrão).**
- **Retirada de `EDEN_UNIFORM_CENSUS` (`UB0`, `AGENTS.md` 5.7):** censo concluído nos dois jogos (`#19`, `#31`). **Liberado ao codador (#3 da fila).**
- **`HT3` (`staged`, desenho proposto pelo revisor em `10.183` §2):** **aceito e fechado pelo planejador** (fecha `10.181`, `HT3-B1`, `HT3-B2` e `PD2-E4e-B1`). Mantido **por último na fila** (atrás de `FN2-F1`, `GR1-F1`, `BW-F1` e `UB2` assim que aprovados).
- **6 falhas pré-existentes da suíte `tests.exe` (`10.179`):** registradas em `docs/backlog.md`.

#### 3. Contratos e deltas para rodada única do revisor (`docs/inbox/reviewer.md`)

##### 3.1 `FN2-F1` — correção do deadlock de `posted_fence=post` (classe: contrato)

**Causa raiz verificada no código:**
1. Em `vk_rasterizer.cpp:6759-6770` (`TryPostFence`), `fence_manager.PostFenceOnBack(sync_point)` (`:6767`) roda **antes** de `EndPostedPacket(*slot)` (`:6770`) e **com `R` rodando**, chamando `syncpoint_manager.IncrementGuest(*sync_point)` (`fence_manager.h:275`).
2. `SyncpointManager::Increment` (`syncpoint_manager.cpp:81-89`) trava `syncpoint_manager.guard` e executa `guest_action_storage` **segurando `guard`**.
3. O único chamador de `RegisterGuestAction` no código é `GPU::Impl::RequestComposite` (`gpu.cpp:614`, na `GPUBack`), cuja ação é `CompositeObserved` → `RendererVulkan::Composite` (`renderer_vulkan.cpp:235`). `Composite` **não chama `CatchUpRender`**, grava em `scheduler` (`:269-291`) concorrentemente com `R` e chama `rasterizer.TickFrame()` (`:303`) → `CatchUpRender()`, esperando `R` **enquanto segura `syncpoint_manager.guard`** — deadlock AB/BA direto com `IncrementHost` (`syncpoint_manager.cpp:66`) na `GPUFencingThread` / `R`.
4. Na ordem inversa (`SignalSyncPoint` postado antes de `RequestComposite`), `RegisterGuestAction` (`syncpoint_manager.h:46`) dispara `Composite` imediatamente **segurando `guard`** se `syncpoints_guest[id] >= expected_value`, recriando a mesma corrida com `R` / deadlock com `guard`.

**Delta de contrato (terceira regra: 0 travas novas; 0 esperas novas no caminho comum; trabalho na trás = 1 teste por `SignalSyncPoint`):**
1. **`SyncpointManager::HasPendingGuestAction(u32 syncpoint_id) const`:** sob `guard` (ou contador atômico por syncpoint mantido em `RegisterGuestAction`/`IncrementGuest`/`DeregisterGuestAction` — zero lock no caminho quente), informa se `guest_action_storage[syncpoint_id]` não está vazia.
2. **Em `DecidePostedFenceReading` / `TryPostFence` (`render_view.h:2303`, `vk_rasterizer.cpp:6733`):** para `FencePostKind::SyncPoint`, se `HasPendingGuestAction(*sync_point)` for `true`, recusa o post (motivo novo `GuestAction`, contado na linha `Fence post`) e cai no caminho normal (`CatchUpRender` antes de `SignalSyncPoint` → `R` está parada quando `IncrementGuest` dispara `Composite`, ~30/s = 1× por quadro).
3. **Ordem em `TryPostFence` (`vk_rasterizer.cpp:6767-6770`):** quando posta (sem `GuestAction`), `ResetCoalesced()` antes de `EndPostedPacket(*slot)` e **`IncrementGuest(*sync_point)` depois de `EndPostedPacket(*slot)`**, garantindo que o pacote `Fence` já está na fila antes de o contador guest subir.
4. **Ordem inversa em `GPU::Impl::RequestComposite` (`gpu.cpp:594-616`) e `RendererVulkan::Composite` (`renderer_vulkan.cpp:235`):** dentro do `SyncOperation` de `RequestComposite` (na `GPUBack`, **antes** de chamar `RegisterGuestAction`, portanto **fora** de `syncpoint_manager.guard`), se `posted_fence == Post` (ou sempre, custo 0 quando `R` já alcançada), chamar `rasterizer->PrepareForComposite()` (`CatchUpRender(CatchUpSite::Other)`): assim, se `RegisterGuestAction` disparar imediatamente porque `SignalSyncPoint` já subiu `syncpoints_guest`, `R` já gravou todos os draws do quadro e está parada fora de `guard`!
5. **Casos e mutantes:** (a) `SignalSyncPoint` com `GuestAction` pendente recusa post (`GuestAction`) e alcança `R`; (b) `SignalSyncPoint` sem `GuestAction` posta o pacote antes de `IncrementGuest`; (c) `RequestComposite` chegando após `SignalSyncPoint` postado alcança `R` antes de `RegisterGuestAction` (0 corrida com `scheduler`, 0 `CatchUpRender` sob `guard`). Mutantes: postar com `GuestAction`; chamar `IncrementGuest` antes de `EndPostedPacket`; omitir `PrepareForComposite` antes de `RegisterGuestAction`.
6. **Medir:** FE `#6`–`#9` refeitos (`posted_fence=post,download_lots=positional` sozinho e junto de `DC3+DC3-F2`): abre sem `[SyncOps]`, `signal fence` em `E caught R up` cai de ~3.965/s para ~30/s (`GuestAction`), `signal fence + memory invalidate` (`FN2-D2`) cai, imagem certa.

##### 3.2 `GR1-F1` — correção do `verify disagree` de `guest_read_protection=verify` (classe: contrato; destrava `GR2`)

**Causa raiz verificada no código (`memory.cpp:1080-1157`):**
1. `HandleRasterizerDownload` (`memory.cpp:1101`, `:1123`) chama `DisarmReadTraps(v_address, size)` **antes** de `ReadThroughRasterizer` (`:1131`) chamar `OnCPURead` (que demora ~0,1–2 ms na fila de `SyncOperation` da GPU).
2. **Corrida real entre núcleos (não só falso positivo do `verify`, mas leitura de dados velhos no futuro `GR2`/`owner`!):** Core A vê `armed_before=true` (`:1093`), desarma a página P em `:1123` (no `owner`, devolveria `MemoryPermission::Read` antes dos bytes baixarem!) e entra em `OnCPURead(P)`. Enquanto o download de Core A ainda não terminou, Core B lê P: no `verify` vê `armed_before=false` e `OnCPURead` encontra `FlushFound::Buffer` → **`verify disagree`** (10–15/janela no Ocarina `#15`, 64+ no FE `#16`); no `owner`, Core B passaria pelo fastmem e leria bytes velhos da RAM!
3. Além disso, `DisarmReadTraps` na linha `:1123` desarmava `Memory::read_trap_pages` mesmo quando `current_area` dava hit em `:1127` sem chamar `OnCPURead` (e sem `BufferCache::read_trapped_ranges.Forget`), podendo dessincronizar `read_trapped_ranges` do `Memory::read_trap_pages` se uma escrita GPU posterior supuser a página ainda armada.

**Delta de contrato (terceira regra: 0 travas novas; 0 esperas novas; só muda a ordem do desarme no caminho lento de leitura):**
1. **Mover `DisarmReadTraps` para depois de `OnCPURead` em `ReadThroughRasterizer` (`memory.cpp:1144-1157`), condicionado à geração (`shadow.generation` / `generation_before` capturada antes de `OnCPURead`):** a página lida (e a `area` devolvida, já em `:1152` via `DisarmReadTrapArea`) **só perde a armadilha / recupera `MemoryPermission::Read` depois que `OnCPURead` terminou de pousar os bytes na RAM**, e só se nenhuma nova armação GPU moveu `read_trap_pages.Generation()` nesse intervalo (se moveu, permanece armada para a próxima leitura!).
2. **No caminho `current_area` hit (`memory.cpp:1127`):** se `read_trap_generation` não mudou (`:1113`), nenhuma escrita GPU armou dentro de `current_area` desde que ela foi criada e desarmada — não chamar `DisarmReadTraps` antes do teste de `current_area`.
3. **Auditoria de sítios de `gpu_modified_ranges` no `BufferCache` (codador confere antes de fechar):** confirmar que todo caminho que mantém ou recoloca bytes em `gpu_modified_ranges` (incluindo `DMACopyDevice` `buffer_cache.h:1489-1516`, `LandReadDownload` quando descarta por sobreposição D1 e `ReadTrapFlushArea` quando `early_landed` falha) mantém `read_trapped_ranges` coerente com `Memory::read_trap_pages` (nunca deixa bit em `read_trapped_ranges` para página que já foi desarmada em `Memory`).
4. **Casos e mutantes:** (a) Core A e Core B leem a mesma página armada concorrentemente: página permanece armada até `OnCPURead` de Core A terminar; Core B vê armada (`armed_before=true`, `disagree=0`); (b) nova escrita GPU durante `OnCPURead` de Core A sobe geração e impede o desarme pós-read (`disagree=0`). Mutantes: desarmar antes de `OnCPURead`; desarmar sem checar geração.
5. **Medir:** Ocarina e FE (na praça!) em `guest_read_protection=verify`: `disagree=0` (buffer e image) nos dois jogos → libera **GR2 (`owner`)** contra o teto de ~1 ms / −285 ms/s de `Cache locks: other` medido em `#11`–`#14`.

##### 3.3 `BW-F1` — correção da revogação de páginas `Clean` em `ForEachModifiedRange` (classe: contrato; destrava `BW3`)

**Causa raiz verificada no código (`word_manager.h:322-329`, `buffer_write_states.h:288-302`):**
Em `ForEachModifiedRange(type, clear, query_cpu_range, size, func)`, a linha `:325` chama `RevokeWriteStates(query_cpu_range, size)` sobre toda a faixa do buffer **antes** de `if (clear && type == Type::CPU && !cpu_hint) return;` (`:327`). Como `SynchronizeBuffer` chama `ForEachUploadRange` em buffers limpos inteiros (1–16 MiB) a cada draw (~107k draws/s no FE), `RevokePages` converteu **1.082.304.646 páginas `Clean → Ask`** e as colocou em `candidates`, obrigando `OnOutermostRelease` a reclassificar **1.082.338.863 páginas `Ask → Clean`** em 2.400 quadros (`release_time = 11,65 s`, +21 ms/quadro no FE `#30`).

**Delta de contrato (terceira regra: 0 travas novas; 0 esperas novas; trabalho na trás cai ~1.000×):**
1. **Em `BufferWriteStates` (`buffer_write_states.h`), adicionar `FoldClaimedPages(first, last, visit)`:** varre as words de 64 bits com `load(std::memory_order_seq_cst)` (cada word cobre 32 páginas = 128 KiB). Usa teste SWAR para detectar se **qualquer** página na word está em `State::Claimed` (`10`):
   `const u64 claimed_mask = ((w >> 1) & ~w) & 0x5555555555555555ULL;` (mascarado à faixa `[page, word_end]`).
   - Se `claimed_mask == 0`: **não escreve na word, não revoga `Clean` nem `Quiet`, não adiciona nada em `candidates`** (0 atômicos RMW, 0 trabalho no unlock!).
   - Se `claimed_mask != 0`: para cada página `Claimed`, troca só os 2 bits dela `Claimed → Ask` (`CAS`/`fetch_and` restrito aos bits `Claimed`, preservando `Clean`/`Quiet` vizinhos!) e chama `visit(at)` (que dobra o `WriteMemory` e adiciona só aquela página em `candidates`).
   - **Invariante de ordenação com `Claim` (`Clean → Claimed`):** em `ForEachModifiedRange(Type::CPU, clear=true)`, uma página `Clean` não tem bit `CPU` nem `Untracked`; se um núcleo fizer `Claim` (`Clean → Claimed`) concorrentemente depois do `load(seq_cst)` que viu `Clean`, a escrita do núcleo simplesmente se ordena depois desse `SynchronizeBuffer` (idêntico a tomar `buffer_cache.mutex` 1 ns depois!).
2. **Em `WordManager::ForEachModifiedRange` (`word_manager.h:322-375`):**
   - Para `clear && type == Type::CPU`: antes de `if (!cpu_hint) return;`, chamar **`FoldClaimedWriteStates(query_cpu_range, u64(size))`** (só dobra `Claimed`, **nunca** revoga `Clean`!). Depois, dentro de `IterateWords`, só chamar `RevokeWriteStates` para as **páginas com bit `word != 0`** (ou `clear_mask` sobre páginas que realmente tinham `CPU`/`Untracked` setados e vão mudar/ser lidas em `func`!).
   - Para `clear && type == Type::GPU`: só revogar páginas com `word != 0` (páginas realmente `GPU`-modificadas sendo baixadas e limpas; páginas limpas não são revogadas!).
3. **Casos e mutantes:** (a) `ForEachUploadRange` sobre buffer `Clean` de 4 MiB: `revoked=0`, `classified=0`, todas as páginas seguem `Clean`; (b) mesma faixa com 1 página `Claimed`: só a página `Claimed` é dobrada (`folded=1`), `cpu_hint` sobe, `func` sobe a página, as demais seguem `Clean`; (c) página `Quiet` com bit `CPU` sendo subida em `ForEachUploadRange`: revogada antes de `func` e reclassificada `Clean` na soltura. Mutantes: revogar `Clean` em `FoldClaimed`; pular `FoldClaimed` antes de `!cpu_hint`; não revogar página com `word != 0` antes de `func`.
4. **Medir:** FE na praça `#30` refeita (`cpu_write_buffer_notice=verify,uniform_keep_index=page`): `disagree=0`, `would_take + would_skip ≈ 65,8%`, `pages classified` e `release_time` caindo ~100–1.000×, ocupação da trás dentro do teto de 3% → libera **BW3**!

##### 3.4 `UB2` — cache de fatias de UBO sobrevivendo a `new_binding` e `epoch` (rascunho de contrato; alvo ~90 ms/s da `GPUBack`)

**Evidência medida (`UB0`, `#19` Ocarina e `#31` FE):**
- `BindHostStageBuffers` (`uniform`) custa **90 ms/s** no Ocarina (7,13M cópias, 3,99 GB / 19,4 s; só 15% hit) e **87 ms/s** no FE (3,92M cópias, 2,20 GB / 21,1 s; 48% hit).
- Causas de morte dos keeps: no Ocarina **`epoch = 4,16M` + `new_binding = 2,78M`** contra só `write = 132k` (**98% sem escrita!**); no FE **`new_binding = 1,80M` + `epoch = 1,54M`** contra `write = 470k` (**88% sem escrita!**).
- Verificado no código: `DrainQuietUniformWrites` (`buffer_cache.h:214-230`) invalida todos os keeps (`Death::Epoch`) sempre que `NoteExternalQuietUniformWrite()` sobe `external_quiet_epoch` — hoje chamada em todo `SignalSyncPoint`, `SignalReference`, `ReleaseFences`, `SyncOperation` e `SignalFence` (`vk_rasterizer.cpp:6629-6963`), mesmo quando nenhum byte de guest memory mudou! E `uniform_keeps[stage][slot]` só guarda 1 entrada por `(stage, slot)`, matando o keep a cada troca de objeto/material (`Death::NewBinding`).

**Proposta de contrato em duas fatias independentes (atrás de política `uniform_keep_reuse=off|on|pool`, padrão `on` até A/B + `verify`):**
1. **Fatia A — retirar `NoteExternalQuietUniformWrite` de caminhos que não escrevem em guest memory (ou que já invalidam por endereço):** auditar todos os 11 chamadores de `NoteExternalQuietUniformWrite` (`vk_rasterizer.cpp:6629-6963`). `SignalSyncPoint`, `SignalReference`, `ReleaseFences(false)` pulado, `SyncOperation` e `SignalFence` não escrevem em RAM (downloads de fence passam por `PopAsyncFlushes` → `NoteGuestWrite` → `NoteUniformWrite`; escritas CPU/GPU/DMA/inline/reports já chamam `NoteUniformWrite`). Manter `InvalidateAllUniformKeeps` apenas em: troca de `channel_state`/`gpu_memory`/`CommandMapGeneration`, estouro da fila `quiet_uniform_writes_lost`, mudança de tick do `StreamBuffer` (que já invalida as fatias do command buffer anterior) e qualquer caminho auditado sem endereço.
2. **Fatia B — pool de fatias de UBO por `(DAddr, size)` na janela do command buffer aberto:** substituir o reuso 1-por-`(stage, slot)` por uma pequena tabela associativa/anel fixo (ex. 64 ou 128 entradas, `O(1)`, sem alocação) de `{DAddr addr, u32 size, u64 tick, StreamSlice slice}`, indexada por página em **`UniformKeepPages` (UB1, já validado com `disagree=0` no FE!)**. Uma troca de binding no slot (`new_binding`) **não** mata a fatia anterior: ela segue reutilizável no mesmo `CurrentTick()` até ser expulsa por LRU/anel, até o tick mudar (`Flush`), ou até `NoteUniformWrite` invalidar sua página via `UniformKeepPages`!
3. **Modo `verify` (antes de mudar padrão):** em `uniform_keep_reuse=verify` (já existente ou estendido para `pool-verify`), compara os bytes da fatia reutilizada com `ReadBlockUnsafe(device_addr, size)` (0 mismatches exigidos nos dois jogos).
4. **Terceira regra:** 0 travas novas (tudo sob `buffer_cache.mutex`, já mantida em `BindHostGraphicsUniformBuffer`); 0 esperas novas; trabalho na trás: sai `ReadBlockUnsafe` + `memcpy` + `Request` de staging em ~50–80% dos 7,13M (Ocarina) / 3,92M (FE) bindings/20 s; entra lookup `O(1)` na tabela de 64–128 entradas + marcação de página no `UniformKeepPages` (já existente). **Previsão:** −1,5 a −2,5 ms/quadro nos dois jogos (derrubaria: hit rate < 50% no Ocarina ou ganho < 0,5 ms na trás).


### 10.186 Parecer dos quatro contratos de 10.185 sobre `ec84560f` (revisor, 2026-12-03)

**Veredito:** FN2-F1, GR1-F1, BW-F1 e UB2 voltam como deltas de contrato. A direção dos quatro pacotes vale manter.
[B] abertos: FN2F1-B1, GR1F1-B1, BWF1-B1 e UB2-B2. Os quatro diffs já despachados em 10.185 §2 seguem na fila.

- **[B] FN2F1-B1. A apresentação ainda pode rodar no dono errado e com a trava do syncpoint na mão.**
  A checagem de ação pendente em E cobre o incremento feito por `TryPostFence`; alcançar antes do registro
  cobre o disparo imediato no registro. Porém a ação registrada roda na thread que efetivamente completa o
  syncpoint (`syncpoint_manager.cpp`, `RegisterAction` e `Increment`). O serviço de vídeo também incrementa
  guest e host no caminho normal de entrega de quadros e de parar o decodificador
  (`native_video_decoder.cpp:133,687`). A apresentação recebe fences dos produtores e executa a composição
  diretamente na ação (`gpu.cpp:594–616,623–649`). Chegar adiantado na hora do registro não impede esse
  incremento depois, com a render novamente ativa. A composição pode gravar pelo scheduler e depois esperar
  a render sob o mesmo guard que a conclusão de fence precisa. A rodada FE reproduziu o travamento de FN2;
  a ordem alternativa do vídeo foi verificada pelo caminho de código, sem partida.
  **Fecha quando** a conclusão da apresentação sempre for entregue ao dono do scheduler, e o callback sob
  o guard só publicar que a apresentação está pronta. Eu faria a ação concluir a contagem e sinalizar um
  pedido da GPU, com a aquisição desse pedido e qualquer catch-up fora do guard. Isso preserva o contrato de
  cancelamento de ações existente e evita uma trava por syncpoint no caminho quente. Testar registro imediato,
  ação já registrada, conclusão em thread externa, desligamento e o caso direto sem fences. Neste último,
  `RequestComposite` retorna antes do ponto proposto para alcançar; o mesmo dono precisa valer ali com
  pacotes anteriores pendentes.
- **[D] FN2, ordem e ganho.** O caminho atual incrementa guest antes de entregar a conclusão host
  (`FenceManager::SignalSyncPoint`). Publicar o pacote e só depois incrementar guest permite um host
  imediato passar à frente. Preservar a ordem ou tornar explícito que esse avanço é aceito e demonstrar o
  comportamento dos dois waiters; o modelo de sequência atinge a inversão. No FE, o ganho é o custo combinado
  de fence, invalidação e apresentação, com espera por vaga e cauda. O alvo de ~30/s é hipótese para as ações
  de apresentação, não um teto para os demais motivos de recusa. A via de medição do DC3-F2 continua útil.

- **[B] GR1F1-B1. O retorno de `OnCPURead` não certifica que a área inteira pôde perder a proteção.**
  Mover o desarme para depois fecha a janela reproduzida na leitura normal. Mas `GPU::Impl::OnCPURead`
  devolve a mesma área quando o pedido é descartado (`gpu.cpp:463–538`, `served`); no caminho assíncrono
  espera o tick, mas `FinishRead` não devolve o resultado do pouso (`vk_rasterizer.cpp:5984–5997`).
  Um pouso pode preservar ou descartar intervalos e deixar marca GPU pendente (`buffer_cache.h:936–1010`).
  Geração igual só garante ausência de nova armação visível; não prova que os bytes da área voltaram. O
  efeito em GR2 seria dar fastmem para a próxima leitura, inclusive de outro núcleo, sem nova consulta.
  **Fecha quando** a permissão só for restaurada para a área confirmada, ou a leitura sem confirmação sair
  pela proteção conservadora sem memorizar a área. O desarme deve comparar a geração sob a trava já usada
  para mudar a permissão, tanto para serviço quanto para núcleo do jogo. No acerto do memo não desarmar.
  Testar dois núcleos, descarte e nova armação entre a confirmação e o desarme. Este recorte não exige
  resolver D1 agora.
- **[D] GR1, medida.** No `verify`, separar armação que ocorreu entre a foto e a consulta de falta de
  cobertura que já existia no início. Uma geração global que mudou numa página vizinha não pode transformar
  toda divergência em sucesso. O teto de ~1 ms vem da comparação de proteção no Ocarina; para GR2 vale repetir
  a cena do FE na praça e contabilizar cobertura de imagens, ausente na rodada atual. Medir também o quanto
  cai a espera de terceiros na trava, além dos callbacks evitados.

- **[B] BWF1-B1, antes de BW3. O caminho mais frequente pode pular a passagem que dobra a escrita.**
  `BufferCache::SynchronizeMemoized` retorna num acerto de geração **antes** de `SynchronizeBuffer` e de
  `ForEachModifiedRange` (`buffer_cache.h:3510–3539`). A tomada sem trava cria `Claimed` antes de dobrar
  a escrita nas palavras do rastreador (`buffer_write_states.h`, `Claim` e `OnOutermostTake`). Uma escrita
  que termine entre a dobra da tomada externa e um acerto do memo pode continuar invisível ao draw seguinte.
  **Fecha quando** o contrato cobre o memo até nos acertos: a notificação publicada precisa invalidar o memo
  pertinente ou ser observada antes de aceitá-lo, sem exigir varrer o binding inteiro. Reusar a dobra na
  tomada externa e limitar a consulta a páginas tomadas desde a última verificação. Teste: cache limpo,
  escrita publicada depois de tomar a trava externa, acerto de memo no mesmo binding. A redução da revogação
  em `verify` pode entrar separadamente, sem promover `self`.
- **[D] BW, orçamento.** 1,08 bilhão de reclassificações evita a volta daquela regressão, mas não mede o
  custo do SWAR. Uma faixa de 16 MiB ainda percorre 128 palavras atômicas por consulta mesmo sem claims.
  Medir palavras varridas e tempo na Trás; em `verify`, sem escritores de `Claimed`, preservar a saída
  barata. Para as mutações de estado, diferenciar as páginas do callback das que mudam de fato: em CPU a
  rotina também limpa `Untracked` (inclui páginas vindas de `CachedCPU`). Os 65,8% são oportunidade
  medida, com a promoção condicionada à ocupação e à cauda.

- **[B] UB2-B2. Parte das publicações sem aviso de página foi tratada como se já invalidasse keeps.**
  `NoteGuestWrite` só avança a geração de geometria
  (`buffer_cache_base.h:407–409`). O caminho de pouso das fences chama esse aviso e grava os bytes
  (`buffer_cache.h:2185–2191`), sem chamar `NoteUniformWrite`. Reports também escrevem diretamente
  (`query_cache.h`, `FinishCounterReport` e `CounterReportAt`); a revisão deve distinguir publicação
  direta, coalescida e atrasada. Retirar a época de uma fence que libera essas escritas, mantendo um keep
  da mesma região, pode religar bytes antigos no mesmo tick. Um pool estende a exposição também quando
  o mesmo endereço volta a outro binding. **Fecha quando** cada aviso global eliminado tiver ausência de
  escrita demonstrada ou aviso por faixa ordenado com a publicação e com a consulta do pool. Começar
  pelo release comprovadamente vazio e conservar a proteção dos caminhos não auditados; para o resto,
  reaproveitar o aviso de escrita por faixa com a ordem de cada produtor. Casos: download que pousa depois
  da fence e report que pisa em UBO no tick corrente, ambos com reutilização posterior.
- **[D] UB2, oportunidade e arquitetura.** 87–90 ms/s é o custo inteiro de uniformes, não de cópias
  removíveis. `epoch` inclui troca de canal, mapa e estouro; `new_binding` diz que o slot mudou, não
  que a chave voltou antes do próximo tick. O pool por faixa no mesmo tick e com capacidade fixa é uma
  boa fatia, desde que a evicção tire só a referência do reuso e deixe a vida do staging com o scheduler.
  Medir A e B separadamente, hits por tick, bytes copiados, colisões, manutenção do índice de páginas
  e cauda. A verificação deve fazer a mesma decisão de hit do pool em sombra e confirmar bytes antes
  da promoção; o `verify` de slots atual, sozinho, não mede o pool.

**Rodou:** leitura dos quatro contratos e dos caminhos de apresentação, readback, memo e keeps, além de três
sondas de sequência em modelo. **Não rodou:** Vulkan, jogo ou A/B na nuvem; números de jogo vêm de 10.184/10.185.

### 10.187 Deltas de contrato: `DC3-F2` (`page_ledger.h:1200`), `FN2-F1`, `GR1-F1`, `BW-F1` e `UB2` (planejador, 2026-12-03; sobre `909e178`)

Responde ao relato do codador sobre a lacuna em `DC3-F2` (`page_ledger.h:1200`) e fecha os quatro `[B]` (mais os `[D]` relevantes) do parecer `10.186` em rodada única de revisão (`docs/inbox/reviewer.md`). Todos os caminhos foram verificados no código antes de escrever os deltas.

#### 1. `DC3-F2` (e proteção de `U4` / `NoteRenderTargets`) — lacuna de sincronização em `page_ledger.h:1200`

**Causa raiz confirmada no código (`page_ledger.h:380-418, 986-1011, 1199-1200, 1219-1220`, `render_thread.h:541`, `vk_rasterizer.cpp:1258`):**
1. **Corrida de 2+ pacotes (reproduzida pelo codador na sonda C++ real do livro):** `LiveImage::Leave` (`:1200`) e `DropLeftover` (`:1220`) avaliam `ledger.RetirePosition()` (`posted_published.load(acquire) + 1`) **antes** de `LedgerWriter::Raise` (`:406`) incrementar `retire_epoch`. Se `posted_published == 10`, `Leave` captura `position = 11` e pausa antes de `:406`; `E` lê `RetireEpoch() == E0`, acerta o memo no pacote `11` (publica `11`), lê `RetireEpoch() == E0` de novo e acerta o memo no pacote `12` (publica `12`). `Leave` então sobe `retire_epoch`, grava `pending.Raise(P, 11)` e apaga `live_images` — deixando o pacote `12` sem cobertura. **O mesmo mecanismo também afeta `NoteRenderTargets` sob `render_marks=ledger`.**
2. **Janela de criação inicial do memo `DC3-F2`:** quando um dispatch frio (`10`) popula o memo `DC3-F2` para uma imagem escrita que `R` ainda não registrou em `TextureCache` (`LiveImagePages` = `0`), um dispatch seguinte (`11`) antes de `R` jogar `10` veria a mesma `RetireEpoch()` sem o bit `live_images` ligado; pular `pending.Raise(P, 11)` deixaria `pending == 10` (escrita de stream esperaria `UpTo(10)` e correria à frente de `11`).

**Delta de contrato (terceira regra: 0 travas novas; 0 esperas novas; em `E`: 1 `seq_cst` store em `EndPostedPacket` + 1 load `Played()` no acerto do memo):**
1. **Ordenação Dekker `seq_cst` em `page_ledger.h` + `render_thread.h` (commit próprio, antes de `U4` padrão):**
   - Em `render_thread.h:541`: `posted_published.store(number, std::memory_order_seq_cst)`.
   - Em `page_ledger.h:986`: `RetireEpoch()` lê `retire_epoch.load(std::memory_order_seq_cst)`.
   - Em `page_ledger.h:1008`: `RetirePosition()` lê `source->load(std::memory_order_seq_cst) + 1`.
   - Em `Retire` / `LedgerWriter` (`page_ledger.h:380-418, 1199-1200, 1219-1220`): em vez de pré-avaliar `position` como argumento, `LedgerWriter` recebe o leitor de posição (ou `const PageLedger&`). Na primeira faixa descoberta em `Raise`: **(a)** `retire_epoch->fetch_add(1, std::memory_order_seq_cst)`, **(b)** **só depois** lê `position = ledger.RetirePosition()` uma vez para todo esse `Retire`, **(c)** `pending.Raise(run, position)`, **(d)** `live.ClearPages(run)`.
   - **Prova:** para qualquer pacote `m` (11, 12, ..., `m`) que acertou o memo sob `E0`, `E` já executou `posted_published.store(m - 1, seq_cst)` antes de `retire_epoch.load(seq_cst) == E0`. Na ordem total `seq_cst`, `store(m - 1) < load(E0) < fetch_add(retire_epoch) < load(posted_published)`, logo `Retire` lê `posted_published >= m - 1` e grava `position >= m` (cobrindo 11, 12, ..., `m`). Todo pacote iniciado após `fetch_add` vê `E0 + 1` e erra o memo.
2. **Janela de criação no memo `DC3-F2`:** cada entrada fria do memo guarda `armed_packet = number` (o 1º pacote que marcou e vai registrar a imagem em `R`). Um acerto do memo só pula `MarkSurfacePages` / `pending.Raise` quando **`render_thread->Played() >= entry.armed_packet`** (além de `(TIC convertida, map_gen, RetireEpoch)` iguais). Enquanto `Played() < armed_packet`, marca normalmente (sem empurrar `armed_packet` para frente, para fechar assim que `R` jogar o 1º pacote).
3. **Casos e mutantes:** (a) sonda real do codador: 2+ dispatches (11 e 12) com `Leave` em andamento — com a ordem Dekker, ou `12` erra o memo ou `Retire` grava `position >= 12` (guarda espera até 12); (b) 2º dispatch antes de `R` jogar o 1º (`Played() < armed_packet`, imagem ainda não viva) não pula `pending.Raise`; (c) `NoteRenderTargets` sob a mesma corrida de `Leave`. Mutantes: ler `RetirePosition()` antes de `retire_epoch.fetch_add(1)`; aceitar hit do memo `DC3-F2` com `Played() < armed_packet`.
4. **Sequência:** `U4` padrão (`render_marks=ledger`) pausa até este delta ser aprovado e o commit do `page_ledger.h` entrar antes dele.

#### 2. `FN2-F1` — fecha `FN2F1-B1` e `[D]` (apresentação sempre no dono do scheduler, fora de `guard`, preservando ordem guest-antes-de-host)

**Delta sobre `10.185` §3.1 (adota a arquitetura de `10.186` `FN2F1-B1`; zero lock e zero checagem nova em `SignalSyncPoint`):**
1. **A ação do syncpoint nunca executa `Composite` (`gpu.cpp:580-650`):**
   - `GPU::Impl::RequestComposite`: extrai `RunCompositeOnOwner(layers, path, fences)` que **(a)** chama `renderer->ReadRasterizer()->PrepareForComposite()` (`if (render_thread && !render_thread->OnRender()) CatchUpRender(CatchUpSite::Other);`) e **(b)** chama `CompositeObserved(layers, path, fences)`.
   - Caso `num_fences == 0` (`"direct"`): já roda dentro do `SyncOperation` de `RequestComposite` no dono do `TickWork`, fora de `guard` → chama `RunCompositeOnOwner(composite_layers, "direct", {})` (fecha o caso direto com pacotes anteriores pendentes!).
   - Caso `num_fences > 0`: quando `executer` zera `request_swap_counters[current_request_counter]` (sob `syncpoint_manager.guard`, seja no registro imediato, em `TryPostFence` na `GPUBack`, ou em thread externa como `native_video_decoder.cpp:133,687`), devolve o índice para `free_swap_counters` e **apenas publica o pedido na GPU**: chama `EnqueueComposite(composite_layers, composite_fences)`, que faz:
     1. `sync_ops.Push([this, layers, fences] { RunCompositeOnOwner(layers, "syncpoint action", fences); })` — trava folha (`sync_ops.mutex`), não bloqueia, sem fila limitada; **em `SyncRequests::Push`, se `stopped` já for `true`, descarta imediatamente (destrói o request, incrementa `abandoned` e retorna `0`)** para nada ser enfileirado após `BeginShutdown()`.
     2. Se `Push` aceitou (`fence != 0`), chama **`gpu_thread.WakeForSyncWork()`** (não-bloqueante, **sempre `block = false`**, nunca `EmplaceWait` nem `cv.wait` sob `guard`!): tenta `state.queue.TryEmplace(GPUTickCommand{}, ++state.last_fence, false)` sob a trava folha `state.write_lock`; se a fila estiver cheia, acende `pending_sync_tick.store(true, seq_cst)` (lido e zerado pela `GPUFront` antes de dormir em `PopWait`, despachando `TickWork`!). **Verificado no código (`gpu_thread.cpp:195,239`, `sync_requests.h:30`):** nem `sync_ops.mutex` nem `state.write_lock` jamais tomam `syncpoint_manager.guard`, nem bloqueiam — zero AB/BA tanto em modo assíncrono quanto síncrono (`!is_async`).
2. **Ordem guest-antes-de-host preservada em `TryPostFence` (`vk_rasterizer.cpp:6767-6770`, fecha `[D]` de `10.186`):**
   - Como `executer` não chama `Composite`, `CatchUpRender` nem `scheduler`, **`TryPostFence` mantém `fence_manager.PostFenceOnBack(sync_point)` antes de `EndPostedPacket(*slot)`** (ordem exata do caminho atual: `IncrementGuest` sempre antes de `IncrementHost`, sem inversão possível!).
   - **Retirado `HasPendingGuestAction` de `10.185` §3.1:** 0 atômicos/travas extras por `SignalSyncPoint` e 0 recusas no present! Como `TryPostFence` roda na `GPUBack`, o `RunCompositeOnOwner` enfileirado em `sync_ops` só roda no próximo `TickWork` da `GPUBack` (depois de `EndPostedPacket(*slot)` já ter postado o pacote `Fence` e todos os draws anteriores), e então `PrepareForComposite()` alcança `R` fora de `guard`.
   - Em `LendDraw` (`vk_rasterizer.cpp:2354,4309`): se `R` servir `TickWork` durante um draw emprestado, `E` já está estacionada com 0 pacotes pendentes e `OnRender()` é `true` (`PrepareForComposite()` é no-op seguro e `R` é o dono exclusivo do `scheduler`).
3. **Desligamento (`core.cpp:536,581,585`):** `BeginShutdown` chama `sync_ops.Stop()` e drena `ServeSyncRequests()`; `ClearPendingActions()` descarta `executer`s restantes; qualquer `IncrementGuest` tardio entre `BeginShutdown` e `ClearPendingActions` encontra `sync_ops.stopped == true`, descarta imediatamente em `Push` e não chama `WakeForSyncWork()`.
4. **Terceira regra:** 0 travas novas; 0 esperas novas; trabalho na trás = 1 `Push` não-bloqueante por apresentação (~30–60/s).
5. **Casos e mutantes (os 5 exigidos em `FN2F1-B1`):** (a) registro imediato (`syncpoint >= expected` no `RegisterGuestAction`); (b) ação já registrada completada por `TryPostFence`; (c) conclusão em thread externa (simula `native_video_decoder`) executa `Composite` no dono e fora de `guard`; (d) desligamento (`Stop` + `ClearPendingActions` + `IncrementGuest` tardio); (e) caso direto `num_fences == 0` com pacotes pendentes alcança `R` antes de `Composite`. Mutantes: chamar `Composite` dentro de `executer`; omitir `PrepareForComposite()` no caso direto ou no enfileirado; chamar `TickGPU(false)` bloqueante sob `guard`; não descartar em `Push` após `Stop`.

#### 3. `GR1-F1` — fecha `GR1F1-B1` e `[D]` (desarme só para área confirmada e checado sob `read_trap_mutex`)

**Delta sobre `10.185` §3.2 (adota integralmente `10.186` `GR1F1-B1`):**
1. **Confirmação explícita em `RasterizerDownloadArea` (`rasterizer_interface.h`, `gpu.cpp:463-544`, `vk_rasterizer.cpp:5983-5997`, `buffer_cache.h:932-1188`):**
   - Adicionar `bool clean_for_disarm{false}` em `VideoCore::RasterizerDownloadArea` (padrão conservador `false`).
   - Em `GPU::Impl::OnCPURead`:
     - `raster_area.preemtive == true` (`GetFlushArea` não achou nada modificado pela GPU na área): `clean_for_disarm = true`.
     - `!served` (descartado no shutdown, `gpu.cpp:517`): `clean_for_disarm = false` (não memoriza `current_area`, não desarma).
     - `served` com `read_tick != 0`: `FinishRead(read_tick, area.start_address, area_size)` espera o tick, toma `buffer_cache.mutex` (mesma trava já tomada em `vk_rasterizer.cpp:5993`, zero trava nova), chama `LandReadDownloads(read_tick)` e retorna `bool` sob a mesma trava: `true` **somente se** `!buffer_cache.IsRegionGpuModified(start, size)` (nenhuma faixa GPU pendente restou na área após o pouso — cobre `dropped`, `dropped_for_batch` e faixas preservadas).
     - `served` com `read_tick == 0` (flush síncrono / sem tick assíncrono pendente): o próprio `SyncOperation` (ou `TakeReadDownloadTick` sob `buffer_cache.mutex`, já tomada) devolve `bool confirmed = !buffer_cache.IsRegionGpuModified(start, size)` (e, se `found == Image`, após `FlushRegionForRead` síncrono de texturas). `raster_area.clean_for_disarm = confirmed`.
2. **Ordem do desarme e verificação sob `read_trap_mutex` (`memory.cpp:802-874, 1080-1157`):**
   - **Remover** `DisarmReadTraps` antes de `ReadThroughRasterizer` em **ambos** os caminhos: thread de serviço (`memory.cpp:1101`) e núcleo do jogo (`memory.cpp:1123`).
   - **No hit de `current_area` (`memory.cpp:1127`):** não desarmar (apenas `return`).
   - **Capturar `generation_before = read_trap_pages.Generation()` antes de `OnCPURead`** (tanto para núcleo quanto para serviço, sempre que `read_traps_policy || guest_read_protection != Blanket`).
   - **Após `OnCPURead` em `ReadThroughRasterizer`:**
     - Rodar `VerifyRead` (em `verify`, mantendo a checagem por página `ReadTrapArmed(v_address, size)` para que geração global em página vizinha nunca mascare `disagree`, conforme `[D]`).
     - Se **`!area.clean_for_disarm`**: **não desarmar** e devolver área vazia `{}` (assim o núcleo não memoriza `current_area` e a próxima leitura segue conservadora).
     - Se **`area.clean_for_disarm`**:
       1. Desarmar `[v_address, v_address + size)` via **`DisarmReadTrapsIfUnchanged(v_address & 0xffffffffffffULL, size, generation_before)`**, que compara `generation_before` **sob `read_trap_mutex`** (usando `read_trap_pages.DisarmArea(...)`, a mesma trava já usada para mudar a permissão — para serviço e núcleo).
       2. Para a área mais ampla (`area.start_address..end_address`, em `guest_read_protection != Blanket`): manter `gpu_device_memory->DisarmReadTrapArea(..., generation_before)` (que já compara sob `read_trap_mutex`, `memory.cpp:809-816`).
3. **Auditoria de `read_trapped_ranges`:** codador confere que todo caminho que mantém ou recoloca bytes em `gpu_modified_ranges` (`DMACopyDevice`, `LandReadDownload` descartado, `ReadTrapFlushArea` sem `early_landed`) mantém `read_trapped_ranges` coerente.
4. **Terceira regra:** 0 travas novas; 0 esperas novas; trabalho na trás = 0 (consulta de confirmação roda na thread leitora sob `buffer_cache.mutex` já mantida em `FinishRead`).
5. **Casos e mutantes:** (a) dois núcleos leem a mesma página armada concorrentemente (proteção só cai após confirmação; Core B vê armada, `disagree=0`); (b) descarte (`!served` ou `LandReadDownload` com `dropped` mantendo marca GPU) deixa `clean_for_disarm=false`, não desarma e não memoriza `current_area`; (c) nova armação GPU entre confirmação e `DisarmReadTrapsIfUnchanged` (núcleo e serviço) recusa desarme sob `read_trap_mutex`; (d) acerto de `current_area` não desarma; (e) geração movida em página vizinha não transforma `verify disagree` em `Agree` (`[D]`). Mutantes: desarmar antes de `OnCPURead`; desarmar com `!clean_for_disarm`; memorizar `current_area` com `!clean_for_disarm`; omitir checagem de geração sob `read_trap_mutex`.

#### 4. `BW-F1` — fecha `BWF1-B1` e `[D]` (cobre `SynchronizeMemoized`, zero SWAR em buffers limpos e `Untracked`/`CachedCPU`)

**Delta sobre `10.185` §3.3 (adota integralmente `10.186` `BWF1-B1` e `[D]`; mantém `BW-F1` em `verify`, sem promover `self`):**
1. **`claimed_epoch` + `FoldPendingClaims()` em O(1) (`buffer_write_states.h`):**
   - `BufferWriteStates` mantém `std::atomic<std::uint64_t> claimed_epoch{0}` (incrementado com `release` quando um núcleo publica um `Claim` no anel por núcleo no futuro `BW3`; em `verify` fica sempre `0`) e `BufferWriteStateKeeper` mantém `folded_epoch{0}` sob `buffer_cache.mutex`.
   - `BufferWriteStateKeeper::FoldPendingClaims()` testa **`if (states->ClaimedEpoch() == folded_epoch) [[likely]] return;`** (1 load `acquire` + 1 branch = **zero varredura SWAR de 128 palavras em buffers limpos de 16 MiB**, fechando `[D]`!). Quando `claimed_epoch != folded_epoch`, drena somente as páginas publicadas nos anéis por núcleo desde `folded_epoch`, faz `TryFoldClaimed(page)` (`Claimed → Ask`) e chama `fold(context, page << PageBits)` (`WriteMemory` → sobe `DirtyGeneration` no `memory_tracker` e seta `CPU` + `cpu_hint`!), com fallback de varredura só se o anel sinalizar estouro.
2. **Os três pontos de entrada sob `buffer_cache.mutex` (fecha `BWF1-B1`):**
   - `OnOutermostTake()`: chama `FoldPendingClaims()`.
   - **`BufferCache::SynchronizeMemoized` (`buffer_cache.h:3520`, ANTES de `memory_tracker.DirtyGenerationSum`):** chama `FoldPendingClaims()`. Se uma escrita sem trava (`Claim`) foi publicada enquanto a trava externa já estava tomada, ela é dobrada antes da consulta ao memo, avança `DirtyGeneration`, faz `sync_memo.Clean` errar e sobe os bytes novos!
   - **`WordManager::ForEachModifiedRange` (`word_manager.h:322-375`):**
     - **Antes** de `if (clear && type == Type::CPU && !cpu_hint) return;`: chama **`FoldPendingClaims()`** (não `RevokeWriteStates`!). Em buffers limpos e em `verify`, sai em 1 branch com **0 páginas revogadas**.
     - **Dentro de `IterateWords`** (somente quando `clear == true`), calcula a máscara exata de páginas cujos bits realmente mudam:
       - `Type::CPU` ou `Type::CachedCPU`: `const u64 changed = (word & ~keep) | (untracked_words[index] & clear_mask);` (inclui explicitamente páginas `Untracked` vindas de `CachedCPU`, fechando `[D]`!).
       - `Type::GPU`: `const u64 changed = word & ~keep;`.
       - Se `changed != 0`, revoga **somente** as subfaixas de `changed` (via `IteratePages(changed, ...)`) antes de alterar `state_words`/`untracked_words` e antes de chamar `func`. Páginas `Clean` com `changed == 0` **nunca** são revogadas!
3. **Terceira regra:** 0 travas novas; 0 esperas novas; trabalho na trás cai ~1.000× em `verify` (1 load/branch em buffers limpos, sem varredura SWAR) e mede `revoked`, `classified`, `release_ns` e `folded` no FE `#30`.
4. **Casos e mutantes:** (a) `ForEachUploadRange` em buffer `Clean` de 16 MiB: `revoked=0`, `classified=0`, todas as páginas seguem `Clean`; (b) **caso `BWF1-B1`:** cache limpo, trava externa tomada (`OnOutermostTake`), escrita `Claim` publicada depois no mesmo binding, chamada a `SynchronizeMemoized`: dobra antes de `DirtyGenerationSum`, memo erra e sobe a página; (c) página `Untracked` (vinda de `CachedCPU`) limpa em `ForEachModifiedRange(CPU, clear=true)` é revogada e reclassificada; (d) página `GPU` limpa em `ForEachModifiedRange(GPU, clear=true)` é revogada sem revogar vizinhas limpas. Mutantes: omitir `FoldPendingClaims()` em `SynchronizeMemoized`; omitir `untracked_words[index] & clear_mask` em `changed`; chamar `RevokeWriteStates` na faixa inteira antes de `!cpu_hint`.

#### 5. `UB2` — fecha `UB2-B2` e `[D]` (invalidação por faixa auditada em Fatia A + pool no mesmo tick com `pool-verify` em Fatia B)

**Auditoria completa dos produtores de RAM e dos 13 sítios de `NoteExternalQuietUniformWrite()` (verificada no código em `10.187`):**
1. **`BufferCache::NoteGuestWrite(device_addr, size)` (`buffer_cache_base.h:407-409`):** todos os chamadores já seguram `buffer_cache.mutex` (`BufferCache::PopAsyncFlushes` `:2189`, `TextureCache::PopAsyncFlushes` `fence_manager.h:588`, `LandReadDownload`/`Batch` `:969,:1146`, `DownloadBufferMemory` `:790,:4798,:4806`, `NoteDirectGuestWrite` `vk_rasterizer.cpp:6002`). Passa a chamar `NoteUniformWrite(device_addr, size)` dentro de `NoteGuestWrite` (removendo os 4 `NoteUniformWrite` duplicados adjacentes em `buffer_cache.h:434,1549,4650`). Com `uniform_keep_index=page`, faixa sem keep sai num único teste de bit.
2. **Escritas diretas de reports e QMD fora de `buffer_cache.mutex` (`NoteExternalUniformWrite(addr, size)`):**
   - `BufferCache` ganha uma fila fixa pequena (64 entradas `{DAddr addr, u64 size}`) sob trava folha `external_uniform_writes_mutex` + `std::atomic<bool> external_uniform_writes_pending{false}` (estouro > 64 cai em `external_quiet_epoch.fetch_add(1, release)`, contado).
   - **Produtores (imediatamente após escrever na RAM):**
     - `QueryCacheBase::FinishCounterReport` (`query_cache.h:381-395`): chama `NoteExternalUniformWrite(device, has_timestamp ? 16 : 4)` (cobre publicação direta `is_synced`, coalescida e atrasada na `GPUFencingThread`!).
     - `QueryCacheBase::CounterReportAt` (`query_cache.h:540-548`, ramo early payload): chama `NoteExternalUniformWrite(cpu_addr, has_timestamp ? 16 : 4)`.
     - `KeplerCompute` `add_release` (`kepler_compute.cpp:360-374`, `AddU32AtDevice` / `Write<u32>`): chama `NoteExternalUniformWrite(device, sizeof(u32))`.
   - **Consumidor (`DrainQuietUniformWrites`, `buffer_cache.h:214`, no início de `BindHostGraphicsUniformBuffer` antes de consultar keeps/pool):** lê `external_uniform_writes_pending.load(acquire)`. Se `false` (caminho comum: 1 load), não toca a trava folha; se `true`, drena sob a trava folha, baixa a flag e chama `NoteUniformWrite(addr, size)` para cada faixa.
3. **Classificação exata dos 13 sítios de `NoteExternalQuietUniformWrite()` em `vk_rasterizer.cpp`:**
   - **Retirados (9 sítios — provadamente sem escrita direta ou 100% cobertos por faixa acima):**
     - `ReleaseFences` `Skip` (`:6721`) e `TryPostFence` `Skip` (`:6755`): no-ops comprovadamente vazios.
     - `SignalSyncPoint` (`:6679`), `SignalReference` (`:6693`), `TryPostFence` post (`:6772`) e `ReleaseFences` (`:6728`): downloads pousam por `PopAsyncFlushes` → `NoteGuestWrite` → `NoteUniformWrite`; operações enfileiradas (reports/QMD) chamam `NoteExternalUniformWrite`.
     - `SignalFenceCoalesced` (`:6629`) e `SignalFenceCoalescedDeferred` (`:6647`): todos os chamadores auditados (`query_cache.h:529,533` e `kepler_compute.cpp:385`) chamam `NoteExternalUniformWrite`.
     - `SignalFence` (`:6579`): único chamador é `vk_query_cache.cpp:712` (`[] {}`, vazio).
   - **Mantidos conservadores (4 sítios — proteção preservada, conforme `UB2-B2`):**
     - `SignalFenceBehind` (`:6656`), `SyncOperation` (`:6665`), `WaitForIdle` (`:6963`) e `TryQuietInvalidation` fora da trás (`:6171`).
4. **Entrega e medida em duas fatias separadas (conforme `[D]` de `10.186`):**
   - **Fatia A (`UB2-A`, commit próprio):** itens 1–3 acima, sem alterar o modelo de 1 keep por slot. Validar no Windows em `uniform_keep_reuse=verify` (0 mismatches) + A/B medido no Ocarina e no FE (mede a fração recuperável de `epoch`).
   - **Fatia B (`UB2-B`, commit próprio, atrás de `uniform_keep_reuse=off|on|verify|pool|pool-verify`, padrão segue `on` até A/B + `pool-verify`):** tabela associativa/anel fixo (64 ou 128 entradas, `O(1)`, sem alocação) de `{DAddr addr, u32 size, u64 tick, StreamSlice slice}` válida apenas no mesmo `CurrentTick()` e indexada por página em `UniformKeepPages` (`UB1`). Evicção remove **apenas** a referência de reuso (a vida do staging segue inteira no `scheduler`). `pool-verify` roda a decisão exata de hit do pool em sombra e compara byte a byte com `ReadBlockUnsafe(device_addr, size)` (exige 0 mismatches). Contadores: hits por tick, bytes copiados vs poupados, colisões/evicções, estouros do anel externo, manutenção de `UniformKeepPages` e cauda.
5. **Terceira regra:** 0 travas no caminho quente de bind (trava folha só quando `external_uniform_writes_pending` está acesa); 0 esperas novas; trabalho na trás: sai `ReadBlockUnsafe` + `memcpy` + `Request` nos hits recuperados de `epoch` (A) e `new_binding` (B).
6. **Casos e mutantes (incluindo os exigidos em `UB2-B2`):** (a) download de fence (`PopAsyncFlushes` → `NoteGuestWrite`) pousando sobre UBO no mesmo tick invalida só a faixa dele e não derruba keeps vizinhos; (b) report (`FinishCounterReport` imediato e em thread separada + `CounterReportAt` early payload) pisando em UBO no mesmo tick invalida via `NoteExternalUniformWrite` e o reuso seguinte lê os bytes novos; (c) estouro (>64) da fila externa sobe `external_quiet_epoch` e invalida todos os keeps; (d) `pool` reaproveita fatia após `new_binding` no mesmo tick, invalida na troca de tick e invalida por escrita via `UniformKeepPages`; (e) `pool-verify` acusa mismatch quando uma escrita não é avisada. Mutantes: omitir `NoteUniformWrite` em `NoteGuestWrite`; omitir `NoteExternalUniformWrite` em `FinishCounterReport` ou `CounterReportAt`; omitir fallback de estouro da fila externa; reutilizar entrada do pool em tick diferente.


### 10.188 Parecer dos cinco deltas de 10.187 sobre `cd31cc5c` (revisor, 2026-12-03)

**Veredito:** ordem da retirada de imagem e BW-F1 em `verify` aprovados como fatias. A promoção do U4, o memo
DC3-F2, FN2-F1, o desarme de GR1-F1 e UB2-A voltam com deltas. UB2-B preserva o desenho de pool e depende da
invalidação revisada. [B] abertos: DC3F2-B1, FN2F1-B1, GR1F1-B1 e UB2-B2. BW3 ainda precisa da condição abaixo.
Os diffs de UB0 e HT3 continuam aguardados.

- **[B] DC3F2-B1. `Played()` prova consumo do pacote, mas o memo precisa da cobertura da imagem.**
  A ordem `seq_cst` de 10.187 fecha a retirada com dois ou mais pacotes. O outro lado ainda falha:
  `TryPostClear` alimenta `NoteRenderTargets` antes de `ClearOn` decidir se há algum canal a limpar
  (`vk_rasterizer.cpp:3740–3768,4391–4420`). Um clear vazio pode aposentar o pacote que armou o memo sem
  registrar o alvo. O draw seguinte com o mesmo alvo pode reaproveitar o memo, enquanto a posição já ficou
  atrás de `Played()`. Uma escrita posterior pode passar antes de o draw registrar e ler a imagem. O mesmo
  critério permite um hit no DC3 se a configuração de texturas do primeiro pacote falhar
  (`PlayDispatch`, `vk_rasterizer.cpp:4926–4950`). **Fecha quando** a marca só for pulada com cobertura
  confirmada pelo lado que registrou a imagem, ou quando a posição subir mesmo no hit sem essa confirmação.
  Eu separaria o reaproveitamento de tradução da publicação de cobertura. Os dois memos de alvo
  (`rt_marked` e `rt_cache.Lookup`) precisam obedecer ao mesmo contrato. Testar clear vazio seguido de draw
  no mesmo alvo, e um primeiro dispatch que termina sem registrar a imagem. A troca de padrão do U4 espera
  isso. Medir o custo da publicação de posição em todos os pacotes, especialmente o caminho `sticky`, contra
  os ~8,35 ms/s que o DC3-F2 tenta recuperar.

- **[B] FN2F1-B1 continua aberto no despertar.** Tirar `Composite` do callback e manter guest antes de host
  fecha a parte de propriedade e de ordem. O despertar descrito ainda espera sob `syncpoint_manager.guard`:
  `PushCommand` segura `state.write_lock` **enquanto** chama `EmplaceWait`. Uma fila cheia segura o produtor
  nessa trava até a Frente consumir (`gpu_thread.cpp:239–257`, `bounded_threadsafe_queue.h`, `Emplace`).
  O callback de Fence em E, ao tentar `WakeForSyncWork`, pode ficar atrás desse produtor; a Frente pode
  estar à espera de espaço no anel que E consome. Usar `TryEmplace` depois de adquirir a trava não fecha o ciclo.
  Além disso, verificar um bit antes de entrar no `PopWait` não é suficiente se a notificação chegar no intervalo
  e a fila já estiver vazia. **Fecha quando** o aviso de trabalho puder acordar a Frente sem esperar por espaço ou
  pelo produtor da fila e o aviso fizer parte do predicado da própria espera. Eu usaria a sinalização de trabalho
  pendente antes de qualquer tentativa de inserir um tick, com uma via de despertar independente da trava do
  produtor e consumida também no descanso de canal suspenso. Testar fila cheia, callback vindo de E, publicação
  entre a checagem e o sono e fechamento. Preservar a semântica de fences esperáveis de `SyncRequests`; se a
  rejeição após `Stop` for só para apresentações, usar uma entrada própria. Medir `signal fence + memory
  invalidate`, a espera reaparecida na apresentação e a cauda, inclusive quando o despertar é agregado.

- **[B] GR1F1-B1 continua aberto para imagens.** `GetFlushArea` usa `image.info.forced_flushed` para calcular
  `preemtive`, e liga essa marca **ao consultar**, antes de uma cópia efetiva
  (`texture_cache.h:1158–1181`). Core A acha imagem suja e agenda flush. Antes de A pousar, Core B vê
  `preemtive=true`. Se não houver bytes de buffer na área, B entra no ramo que o delta declararia limpo e
  desarma sem alteração de geração. Esse caminho é a mesma janela de dois núcleos do parecer anterior, agora
  na textura. **Fecha quando** a prova de limpeza da área cobrir textura e buffer. Para imagens, usar confirmação
  no ponto em que a cópia chega ou manter o trap onde só houver uma intenção de download. O pós-`FinishRead`
  proposto cobre as marcas de buffer. Teste de dois núcleos com imagem ainda suja e `forced_flushed` ligado
  pela consulta, sem necessidade de novo armamento. A rodada que viu zero imagens comparadas não cobre o caso.
  O fim do desarme antecipado e a recusa no descarte seguem na direção certa. Antes de GR2, medir tempo do
  teste de confirmação sob a trava e separar leituras de buffer e imagem.

- **BW-F1 em `verify` aprovado.** O recorte de bits e a saída sem varredura atacam diretamente o custo que
  apareceu no FE. A revisão do BW3 precisa fixar a fronteira do dreno: ler a época **antes** de percorrer os
  anéis e só marcar essa época como dobrada. Se o núcleo publicar em um anel já visitado e E guardar a época
  mais nova depois do dreno, o memo pode voltar a aceitar o valor anterior indefinidamente. Publicar o índice
  do anel antes do incremento e testar publicação no meio da passada, além da conclusão do store depois
  da dobra. Usar `folded`, duração do dreno e tempo da Trás para julgar custo; zero desacordos no shadow
  não valida por si só o store sem trava.

- **[B] UB2-B2 continua aberto na invalidação de downloads de imagem.** `TextureCache::PopAsyncFlushes`
  chama `note_guest_write` só no ramo de buffer. No ramo de imagem, `SwizzleImage` escreve na RAM sem
  passar por `NoteGuestWrite` (`texture_cache.h:1447–1488`, `texture_cache/util.cpp:1138–1147`).
  Extender `BufferCache::NoteGuestWrite` deixa esse produtor de fora; retirar a invalidação ampla da fence
  que o entrega pode deixar um keep sobre a faixa escrita elegível no tick. **Fecha quando** o pouso de
  imagem também publicar os endereços efetivamente escritos, inclusive esparsos, ou quando se mantiver a
  proteção ampla na rota em que a faixa não é conhecida. Para reports e QMD, se faltar tradução estável,
  usar o fallback de época previsto. Para escritores externos, declarar o ponto de publicação e garantir
  que o diagnóstico compare um hit depois de uma escrita já publicada; contar amostras concorrentes à
  publicação à parte. O pool de tamanho fixo segue aproveitável. Medir A e B isoladas: 87–90 ms/s ainda é
  teto de todo o trabalho de uniformes, e drenar uma trava folha em cada sequência de reports pode amortecer
  o ganho da fatia A.

**Rodou:** leitura dos cinco deltas e da integração, mais quatro sondas de sequência em modelo (ordem da retirada,
pacote sem imagem, segunda leitura de textura e publicação durante a dobra). **Não rodou:** código dos deltas
ainda não entregue, sem execução Vulkan, jogo ou A/B nesta rodada.

### 10.189 Fechamento dos quatro `[B]` de `10.188` (`DC3F2-B1`, `FN2F1-B1`, `GR1F1-B1`, `UB2-B2`) e despacho das fatias aprovadas (planejador, 2026-12-03; sobre `210477c`)

Despachadas imediatamente ao codador (`docs/inbox/coder.md`) as duas fatias aprovadas em `10.188`: **(a)** ordem Dekker `seq_cst` da retirada de imagem (`page_ledger.h` + `render_thread.h`, `10.187` §1 item 1) e **(b)** `BW-F1` em `verify` (`10.187` §4). Abaixo, os quatro deltas cirúrgicos que fecham os quatro `[B]` restantes de `10.188`, verificados linha a linha no código.

#### 1. `DC3F2-B1` (e liberação de `U4` padrão) — separar tradução de cobertura nos três memos (`rt_marked`, `rt_cache.Lookup` e memo `DC3-F2`)

**Delta sobre `10.187` §1 (substitui `Played() >= entry.armed_packet` por confirmação real no bitmap `LiveImagePages`):**
1. **Novo método `LiveImagePages::All(DAddr address, u64 size) const noexcept` (`page_ledger.h`):** verifica se **todos** os bits de página em `[first_page, last_page]` estão em `1` em palavras de 64 bits (`(word.load(acquire) & mask) == mask`; 4 loads para 1 MiB, 64 loads para 16 MiB).
2. **Contrato único para os três memos (`rt_marked`, `rt_cache.Lookup` em `NoteRenderTargets` e o memo `DC3-F2` em `TryPostDispatch`):**
   - **Reaproveitamento de tradução (chave: `(key, map_gen)`):** cada entrada do memo guarda as faixas de dispositivo já traduzidas (`small_vector<DeviceRange, 4>`). Em acerto com `map_gen` igual e estável, **pula sempre** `GetSubmappedRange`, `GpuToCpuAddress` e as marcas sticky (`marks.MarkRenderTarget` / `marks.MarkImage`, que nunca apagam).
   - **Publicação de cobertura sob `ledger_marks` (`render_marks=ledger|verify`):** cada entrada guarda `confirmed_epoch` (inicialmente `0` / `unconfirmed`). Ao consultar o memo na época `epoch = ledger.RetireEpoch()` (`seq_cst`):
     - Se `entry.confirmed && entry.confirmed_epoch == epoch`: a imagem já teve **todas** as páginas confirmadas vivas em `LiveImagePages` nesta mesma `epoch`, e pela ordem Dekker `seq_cst` já aprovada (`10.187` §1.1) qualquer `Retire` concorrente sobe `pending >= packet` antes de limpar os bits → **pula `pending.Raise` em O(1) (0 varreduras)**.
     - Senão (`!entry.confirmed || entry.confirmed_epoch != epoch`): testa `all_live = all_of(entry.segments, live->All)`.
       - Se `all_live == true`: recheca `ledger.RetireEpoch() == epoch`; se igual, grava `entry.confirmed = true; entry.confirmed_epoch = epoch;` e **pula `pending.Raise`** (se a época mudou durante `All()`, não cacheia e sobe `pending.Raise`).
       - Se `all_live == false` (imagem ainda não registrada por `R`, seja por clear vazio, `PlayDispatch` que falhou em `ConfigureTextureHalf`, ou pacote anterior ainda em voo): **NÃO** marca `confirmed` e **executa `pending.Raise(r.addr, r.size, packet, kind)`** sobre as faixas já traduzidas `entry.segments`!
   - **Unificação de `rt_marked` e `rt_cache.Lookup`:** `rt_marked` só entra no atalho O(1) do conjunto inteiro quando `rt_marked.confirmed && rt_marked.epoch == epoch` (i.e., **todos** os alvos ativos em `rt_key` estavam confirmados em `epoch`). Caso contrário, `NoteRenderTargets` percorre os alvos ativos, reusa a tradução de `rt_cache.Lookup` e aplica a regra acima por alvo (confirmando ou chamando `pending.Raise`).
   - **Higiene em `TryPostClear` (`vk_rasterizer.cpp:3738`):** checar `regs.clear_surface.R || G || B || A || Z || S` antes de chamar `NoteRenderTargets` (clear vazio não marca alvos nem polui o memo; a regra de `LiveImagePages::All` acima garante correção mesmo sem depender desta checagem).
3. **Medição e promoção de `U4`:** medir o custo no caminho `sticky` (que nunca faz `All()` nem `pending.Raise` em acerto) e no caminho `ledger` (contando acertos confirmados, confirmações via `All()` e `pending.Raise` em acertos não confirmados) contra os ~8,35 ms/s de `DC3-F1`. Só após este delta fechar no revisor e entrar no código, `U4` vira padrão `render_marks=ledger`.
4. **Casos e mutantes:** (a) clear vazio seguido de draw no mesmo alvo: clear não confirma (`All() == false`), draw seguinte sobe `pending.Raise` (coberto) e só depois de `R` registrar o alvo um draw posterior confirma `confirmed_epoch`; (b) primeiro dispatch `DC3` cujo `PlayDispatch` termina sem registrar a imagem (`ConfigureTextureHalf` falha): 2º dispatch vê `All() == false` e sobe `pending.Raise`; (c) `rt_cache.Lookup` (troca de 1 alvo mantendo outro não confirmado): alvo não confirmado sobe `pending.Raise`; (d) `Retire` após confirmação cai na prova Dekker `seq_cst` já aprovada. Mutantes: pular `pending.Raise` quando `All() == false`; aceitar `rt_marked` sem `confirmed`; não rechecar `RetireEpoch()` ao gravar `confirmed_epoch`.

#### 2. `FN2F1-B1` — despertar da Frente sem `state.write_lock`, dentro do predicado de espera e no descanso de canal suspenso

**Delta sobre `10.187` §2 (elimina qualquer toque em `state.write_lock` ou `producer.cv_mutex` no despertar):**
1. **Via de despertar independente no consumidor (`common/bounded_threadsafe_queue.h:105-154`, `gpu_thread.cpp:85-135`):**
   - Em `Common::SPSCQueue`: adicionar `std::atomic<bool> aux_wake{false}` (ao lado de `consumer`) e dois métodos que tocam **apenas** a trava folha `consumer.cv_mutex` (nunca `state.write_lock`, nunca `producer.cv_mutex`, nunca esperam espaço na fila!):
     - `void WakeConsumer() noexcept`: sob `std::scoped_lock lock{consumer.cv_mutex}`, faz `aux_wake.store(true, std::memory_order_release);` e depois `consumer.cv.notify_one();`.
     - `bool ConsumeAuxWake() noexcept`: `return aux_wake.exchange(false, std::memory_order_acq_rel);`.
     - `PopWaitResult PopOrWakeWait(T& t, std::stop_token stop_token) noexcept` (`Popped | Woken | Stopped`): em `consumer.cv.wait(lock, stop_token, ...)`, o predicado testa **`read_index != producer.index.load(acquire) || aux_wake.load(acquire)`**. Se `stop_requested()`, retorna `Stopped`; se `read_index != producer.index`, faz pop normal (`Popped`); senão, `aux_wake.exchange(false, acq_rel)` e retorna `Woken` (sem tocar na fila!).
   - **`ThreadManager::WakeForSyncWork()` (`gpu_thread.cpp`):** **não** adquire `state.write_lock` e **não** insere `GPUTickCommand` na fila! Faz apenas:
     1. `state.queue.WakeConsumer();` (acorda `PopOrWakeWait` e nunca perde aviso entre checagem e sono, pois `aux_wake` é setado sob `consumer.cv_mutex` e testado dentro do predicado de `wait`!).
     2. Se `VideoCommon::FrontWake::enabled.load(relaxed)`: `VideoCommon::FrontWake::SessionEvent().Notify(VideoCommon::FrontWake::Origin::Command);` (acorda `GPUFront` no descanso de canal suspenso em `gpu_thread.cpp:101,108`!).
   - **Consumo na `GPUFront` (`gpu_thread.cpp:85-135`):**
     - No topo da iteração (antes de dormir em `FrontWake` quando há canal suspenso **e** quando `PopOrWakeWait` retorna `Woken`, ou com fila cheia): checar **`if (state.queue.HasAuxWake()) [[unlikely]]`** (1 load `relaxed`, zero `LOCK XCHG` no caminho comum!) e só então chamar `ConsumeAuxWake()` e despachar `TickWork()` (`split.Defer([gpu] { gpu->TickWork(); }); split.Publish();` sob split, ou `system.GPU().TickWork();` sem split). Assim o aviso funciona com fila vazia, fila cheia (produtor preso em `EmplaceWait` segurando `state.write_lock`) e canal suspenso, com custo ~0 no caminho comum!
2. **Entrada própria em `SyncRequests` (`src/video_core/sync_requests.h`):**
   - `SyncRequests::Push(Request&&)` fica **inalterado** (preserva 100% a semântica de fences esperáveis para `OnCPURead`, `WaitForComposite` e demais chamadores).
   - Nova entrada `bool SyncRequests::TryPushFireAndForget(Request&& request)` usada exclusivamente por `EnqueueComposite`: sob `sync_ops.mutex`, se `stopped`, destrói `request`, faz `++abandoned` e retorna `false`; senão enfileira, sobe `has_requests` (`seq_cst`) e retorna `true` (e só então `EnqueueComposite` chama `WakeForSyncWork()`).
3. **Terceira regra:** 0 travas no caminho de produtores (só folha `consumer.cv_mutex` no despertar, ~30–60/s); 0 esperas sob `guard`; trabalho na trás = 1 `TryPushFireAndForget` + `WakeForSyncWork` por present; na Frente = 1 load `relaxed` por iteração.
4. **Casos e mutantes:** (a) fila `SPSCQueue` cheia com produtor bloqueado em `EmplaceWait` segurando `state.write_lock`: `WakeForSyncWork()` vindo de `E` / thread externa completa sem bloquear e acorda a Frente; (b) `WakeForSyncWork()` publicado entre `TryPop` falso e a entrada em `PopOrWakeWait` (não perde despertar); (c) canal nativo suspenso dormindo em `FrontWake::SessionEvent()` acorda e despacha `TickWork()`; (d) fechamento (`BeginShutdown` → `Stop()` → `TryPushFireAndForget` retorna `false` sem acordar, enquanto `Push` + `Wait` segue completando normalmente). Mutantes: adquirir `state.write_lock` em `WakeForSyncWork`; checar `aux_wake` fora do predicado de `consumer.cv.wait`; omitir `FrontWake::Notify` / consumo no ramo de canal suspenso; alterar `Push` quebrando `Wait` após `Stop`.

#### 3. `GR1F1-B1` — cobertura de textura (`forced_flushed`) na confirmação de `clean_for_disarm`

**Causa raiz confirmada (`texture_cache.h:1158-1184`, `vk_rasterizer.cpp:5876-5960`):** `TextureCache::GetFlushArea` só cria `area` quando há imagem `ImageFlagBits::GpuModified`, mas liga `image.info.forced_flushed = true` na própria consulta (`:1178`). Um 2º núcleo (Core B) que chega antes de Core A terminar o download vê `preemtive == true` mesmo com a imagem ainda `GpuModified` na GPU.

**Delta sobre `10.187` §3:**
1. **Ramo `preemtive == true` (`GetFlushArea`, `vk_rasterizer.cpp:5876-5940`, `gpu.cpp:463-468`):**
   - `raster_area.clean_for_disarm` só é `true` quando **AMBOS**:
     1. **`!texture_area.has_value()`** (ZERO imagens com `ImageFlagBits::GpuModified` na faixa — nunca confia em `forced_flushed == true` como prova de que os bytes já chegaram à RAM!), **E**
     2. **`buffer_cache` não tem bytes `gpu_modified_ranges` na área**.
   - Se `texture_area.has_value()` com `preemtive == true` (Core B colidindo com `forced_flushed == true` enquanto Core A ainda baixa a textura): `clean_for_disarm = false` → Core B **não desarma** a armadilha e **não memoriza** `current_area`!
2. **Ramo `preemtive == false` (`OnCPURead` executa `FlushRegionForRead` + `FinishRead`):**
   - Dentro do `SyncOperation` em `vk_rasterizer.cpp:5959`, **sob a mesma trava `texture_cache.mutex`** logo após `texture_cache.DownloadMemory(addr, size)` (zero trava nova), calcula `bool textures_clean = !texture_cache.IsRegionGpuModified(start, size)` (`ForEachImageInRegion` checando `ImageFlagBits::GpuModified`; `DownloadMemory` limpa `GpuModified` somente após `SwizzleImage` gravar os bytes na RAM).
   - Sob a trava `buffer_cache.mutex` (em `FinishRead` se `read_tick != 0`, ou no `SyncOperation` se `read_tick == 0`, zero trava nova), calcula `bool buffers_clean = !buffer_cache.IsRegionGpuModified(start, size)`.
   - `raster_area.clean_for_disarm = served && textures_clean && buffers_clean`.
   - *(Qualquer nova escrita GPU em textura ou buffer entre a confirmação e o desarme sobe `read_trap_pages.Generation()` e é recusada por `DisarmReadTrapsIfUnchanged` sob `read_trap_mutex`.)*
3. **Medição antes de `GR2`:** medir o tempo do teste de confirmação sob `texture_cache.mutex`/`buffer_cache.mutex` e separar contadores de leitura de buffer vs imagem.
4. **Casos e mutantes:** (a) **dois núcleos em imagem `GpuModified` sem novo armamento:** Core A consulta `GetFlushArea` (liga `forced_flushed=true`, `preemtive=false`), Core B consulta antes de Core A baixar (vê `texture_area.has_value()` com `preemtive=true`, logo `clean_for_disarm=false`, mantém armadilha armada e não memoriza `current_area`), Core A baixa e limpa `GpuModified` (`textures_clean=true`, `clean_for_disarm=true`) e só então desarma sob `read_trap_mutex`; (b) descarte/queda de `DownloadMemory` deixando `GpuModified` ativo → `textures_clean=false` → não desarma. Mutantes: setar `clean_for_disarm=true` sempre que `preemtive==true`; omitir `textures_clean` no ramo `preemtive==false`.

#### 4. `UB2-B2` — cobertura dos 4 sítios de `SwizzleImage`, via *wait-free* sem trava folha e diagnóstico de concorrência

**Delta sobre `10.187` §5 (cobre 100% dos downloads de imagem, inclusive esparsos, e elimina a trava folha de `NoteExternalUniformWrite` que custaria ~140k locks/s no Ocarina):**
1. **Substituição da trava folha por filtro atômico de 64 bits + tabela *wait-free* de 64 slots (`NoteExternalUniformWrite`):**
   - **Motivação de desempenho:** no Ocarina há ~68,8k reports/s; uma `std::mutex` folha em `NoteExternalUniformWrite` + dreno em `BindHostGraphicsUniformBuffers` geraria ~140k lock/unlocks/s e bounce de cacheline no laço mais quente. Além disso, `BindHostGraphicsUniformBuffers` (`buffer_cache.h:2513`) hoje chama `DrainQuietUniformWrites()` 3–5× por draw (por estágio); passa a chamar **1× por draw** (antes do laço de estágios).
   - **Pré-filtro de 64 bits (`std::atomic<u64> kept_page_filter`):** `E` mantém espelho local `kept_page_filter_local`; ao inserir keep/pool na faixa `(addr, size)` **antes** de `ReadBlockUnsafe`, só executa `kept_page_filter.fetch_or(bits, seq_cst)` quando algum bit sobe `0 → 1` (no máximo 64× por tick, não por bind; só zera quando `kept_uniform_count == 0`).
   - **Escritor externo (`NoteExternalUniformWrite(addr, size)` — 100% *wait-free*, 0 mutexes, 0 spins):** após gravar na RAM, executa `std::atomic_thread_fence(seq_cst)` e lê `kept_page_filter.load(relaxed)`: se `(filter & mask) == 0` (**~95%+ dos reports**, páginas de semáforo/query não têm keep de UBO!), **retorna sem escrever nada em memória compartilhada** (0 bounce com `GPUBack`). No acerto raro: empacota `packed = (first_page_4k << 16) | num_pages` (se `num_pages == 0 || num_pages > 0xFFFF`, sobe `external_quiet_epoch`), tenta `CAS(0 → packed, acq_rel)` em `pending_ext_pages[hash(first_page_4k) & 63]` e seta `has_ext_pages.store(true, release)` + `external_write_pub_serial.fetch_add(1, release)`; em colisão de slot (`expected != 0 && expected != packed`), cai no fallback `external_quiet_epoch.fetch_add(1, release)` (contado!).
   - **Consumidor (`DrainQuietUniformWrites()`, 1× por draw na `GPUBack`, 100% *wait-free*):** `if (!has_ext_pages.load(acquire)) [[likely]]` sai em **1 `MOV` (~0,3 ns)**. Quando `true`: faz `has_ext_pages.store(false, seq_cst)` (Dekker antes da varredura para nenhum `CAS` concorrente se perder), varre os 64 slots (`512 B`, 8 cachelines), zera cada não-nulo com `exchange(0, acq_rel)` e chama `NoteUniformWrite(first_page << 12, num_pages << 12)`.
2. **Os 4 sítios de `SwizzleImage` em `src/video_core/texture_cache/texture_cache.h` (`:1472`, `:1528`, `:227`, `:1115`):**
   - Ajudante comum `NoteSwizzledImageWrite(memory, image, gen_before, note_range, note_epoch)`:
     - Após `SwizzleImage(*gpu_memory, image.gpu_addr, image.info, copies, ...)`, verifica `image.guest_size_bytes != 0 && MapGeneration::Stable(gen_before) && memory.CommandMapGeneration() == gen_before`.
     - Se estável: percorre `VideoCommon::NoteMappedGuestWrite(memory, image.gpu_addr, image.guest_size_bytes, note_range)` (cobre contíguas e **esparsas** segmento a segmento; se qualquer subsegmento de `GetSubmappedRange` não traduzir, aciona `note_epoch()`).
     - Se instável ou `guest_size_bytes == 0`: chama `note_epoch()` (`buffer_cache.NoteExternalQuietUniformWrite()` — fallback conservador!).
   - **Sítios 1 e 2 (`PopAsyncFlushes` `:1472` e `:1528`, já seguram `buffer_cache.mutex` via `fence_manager.h:586`):** `note_range` = `note_guest_write` (`buffer_cache.NoteGuestWrite` → `NoteUniformWrite`), `note_epoch` = `buffer_cache.NoteExternalQuietUniformWrite()`.
   - **Sítios 3 e 4 (coletor `:227` e `TextureCache::DownloadMemory` `:1115`, seguram só `texture_cache.mutex`):** `note_range` = `buffer_cache.NoteExternalUniformWrite(addr, size)` (via *wait-free* acima), `note_epoch` = `buffer_cache.NoteExternalQuietUniformWrite()`.
3. **Fallback de mapa instável em `kepler_compute.cpp:370-377`:** onde `add_release` traduz `address` com `CommandMapGeneration()`: se `device && Stable(generation) && CommandMapGeneration() == generation`, chama `NoteExternalUniformWrite(*device, sizeof(u32))`; **senão, chama `NoteExternalQuietUniformWrite()`** (fallback de época).
4. **Ponto de publicação e separação de amostras concorrentes no `verify` / `pool-verify`:**
   - **Ponto de publicação:** todo escritor externo (`FinishCounterReport`, `CounterReportAt`, `kepler_compute` `add_release`, `TextureCache` GC/`DownloadMemory`) publica sua faixa (ou `epoch`) **imediatamente após** gravar os bytes na RAM, avançando `external_write_pub_serial` (`release`) junto da publicação (ou após o pré-filtro `kept_page_filter` descartar).
   - **Diagnóstico `verify` / `pool-verify`:** lê `pub_before = external_write_pub_serial.load(acquire)` antes de `DrainQuietUniformWrites` + comparação; num mismatch de bytes contra `ReadBlockUnsafe`, recheca `external_write_pub_serial.load(acquire) != pub_before || has_ext_pages.load(acquire)`. Se moveu, conta à parte como **`concurrent_external_write`**; só conta **`missed_invalidation`** (bug real, exige `0`) quando a escrita já estava publicada antes de `DrainQuietUniformWrites`!
5. **Medição separada de A e B (`[D]`):** medir Fatia A e Fatia B isoladas, incluindo acertos do pré-filtro `kept_page_filter`, drenos da tabela de 64 slots e colisões/fallbacks de época.
6. **Casos e mutantes:** (a) `TextureCache::PopAsyncFlushes` (`is_swizzle == true`, contígua e esparsa) pousando sobre UBO no mesmo tick invalida o keep/pool da faixa sem derrubar keeps vizinhos; (b) remap concorrente durante `SwizzleImage` ou `kepler_compute` `add_release` aciona fallback `external_quiet_epoch`; (c) `TextureCache::DownloadMemory` / GC sobre UBO invalida via `NoteExternalUniformWrite`; (d) escritor externo em página com keep ativo passa pelo pré-filtro, grava na tabela *wait-free* e `DrainQuietUniformWrites` invalida; colisão de slot aciona `external_quiet_epoch`; (e) `verify` distingue escrita já publicada (`missed_invalidation`) de escrita concorrente durante a comparação (`concurrent_external_write`). Mutantes: omitir `NoteSwizzledImageWrite` em `PopAsyncFlushes` (`is_swizzle`); omitir fallback de mapa instável em `SwizzleImage` ou `kepler_compute`; omitir `fetch_or(seq_cst)` antes de `ReadBlockUnsafe`; omitir `has_ext_pages.store(false, seq_cst)` antes da varredura dos 64 slots; omitir `NoteExternalUniformWrite` em GC/`DownloadMemory`.

#### 5. Nota registrada para o futuro `BW3` (condição de `10.188`)

Fica registrada no contrato de `BufferWriteStateKeeper` (já aplicada no `BW-F1` despachado hoje): o dreno lê `const u64 target = states->ClaimedEpoch()` **antes** de percorrer os anéis por núcleo e grava **`folded_epoch = target`** (nunca relê uma época mais nova depois do dreno). No futuro `BW3`, o produtor publica o índice no anel **antes** de incrementar `claimed_epoch` (`release`), com testes para publicação no meio da passada do dreno e conclusão do store depois da dobra.

#### 6. Auditoria preventiva de regressão no caminho quente (`10.187`–`10.189`, diretriz do usuário 2026-12-03)

Conferência linha a linha de todos os custos no caminho quente antes da implementação:
- **`page_ledger.h` + `render_thread.h` (Dekker `seq_cst`):** `posted_published.store(..., seq_cst)` custa ~18–22 ciclos (~4,5 ns × 115k/s ≈ **0,5 ms/s = 0,018 ms/quadro**) desde que a linha fique em estado `M` no L1D da `GPUBack`. **Adicionado ao contrato despachado:** `alignas(64)` em `next_number` (`render_thread.h:692`, isolando `posted_published` da cauda de `ring`) e `alignas(64)` em `retire_epoch` (`page_ledger.h:1084`, isolando das pontas só-leitura `marks`/`pending`/`live_images`). Medir no Windows; se mostrar >0,2 ms, avaliar alternativa assimétrica.
- **`UB2-A`:** removida a `std::mutex` folha de `NoteExternalUniformWrite` (~140k locks/s evitados) em favor do pré-filtro `kept_page_filter` + tabela atômica *wait-free* de 64 slots + `DrainQuietUniformWrites` 1× por draw (em vez de 3–5× por estágio).
- **`FN2-F1`:** `HasAuxWake()` em load `relaxed` (`[[unlikely]]`) na `GPUFront` evita `LOCK XCHG` no caminho de listas; `WakeConsumer` só roda ~30–60/s.
- **`DC3F2-B1` / `GR1F1-B1` / `BW-F1`:** `confirmed_epoch` mantém O(1) nos hits de `rt_marked`/`DC3-F2` (`All()` só 1× após `Retire`); `GR1F1-B1` adiciona 1 branch em `preemtive` e 1 busca sob trava já tomada no caminho lento (~100/s); `BW-F1` reduz `release_time` de 11,65 s para ~0 ms em `verify`.



### 10.190 Parecer dos quatro ajustes de 10.189 sobre `3bcbea45` (revisor, 2026-12-03)

**Veredito:** DC3F2-B1 fechado no desenho. O memo pode ir ao codador. U4 padrão espera a revisão do diff
e a cauda no Windows. O mecanismo de despertar de FN2-F1 e a confirmação conservadora de GR1-F1 podem
seguir como fatias, observadas as condições abaixo. Há deltas localizados para FN2F1-B1, GR1F1-B1 (antes de
desarmar texturas ou ligar GR2) e UB2-B2. A fila já despachada continua aguardando diffs.

- **DC3F2-B1 fechado.** Uma tradução reutilizada deixa de afirmar que uma imagem existe. Os três memos
  só pulam a posição com confirmação de todas as páginas na mesma época; um clear vazio ou dispatch
  que não registrou imagem mantém a publicação no próximo hit. Manter `GuardStable` e o fallback
  de marcação incerta nas rotas com buracos ou remap. Limitar o crescimento das faixas guardadas e
  medir alocações no caminho frio. Alinhar `next_number` evita dividir a cauda do anel com os números
  publicados, mas a linha de `posted_published` segue sendo lida por outras threads. Os ~0,5 ms/s são
  estimativa; medir também no braço em que a render está atrasada.
- **[D] U4, padrão.** O contrato de cobertura fecha no desenho. Em 10.184, o Ocarina registrou 21 contra
  12 e 101 contra 34 quadros acima de 40 ms/min, respectivamente, com a imagem certa e zero esperas
  inteiras e limitadas no `ledger`. Isso basta para manter a regressão de cauda em investigação,
  apesar de as médias quase empatarem. Repetir o par depois do memo com a mesma janela nos dois braços,
  e ler custo por draw, piores quadros e 1% low. A unificação do livro segue útil.

- **[B] FN2F1-B1, integração da fila.** O despertar agora tem uma via fora da trava do produtor e dentro
  do predicado da espera, que fecha o ciclo do parecer anterior. Ainda falta preservar a identidade dos
  pedidos que têm waiter. `SyncRequests::ServeQueued` avança `current_fence` por **cada** item retirado;
  `Push` entrega o número a partir de `last_fence` (`sync_requests.h`, `Push`, `ServeQueued`, `Wait`).
  O novo caminho especifica enfileirar sem dizer que também reserva número. Se uma apresentação for
  servida antes de um readback com fence, o waiter pode voltar antes de o readback escrever seus
  resultados, inclusive com ponteiros para a pilha. **Fecha quando** toda apresentação aceita ocupar um
  número da mesma sequência, ou itens sem fence forem explicitamente excluídos da contagem em ambos os
  lados. Eu faria a entrada nova usar o mesmo enfileiramento numerado sob o mutex e descartar somente
  o identificador retornado. Além disso, o resultado `Woken` já consome o bit pela proposta; deve disparar
  `TickWork` diretamente, sem exigir `HasAuxWake()` de novo. No ramo suspenso, fazer a última consulta
  do bit depois de `FrontWake::Arm()` para o `Arm` não apagar uma notificação intermediária. Testar
  apresentação, readback, apresentação em ordem e ambas as transições de sono. Medir a espera total
  até a composição e a cauda, com a fila sob pressão.

- **[B] GR1F1-B1, rearmação de textura.** O caso de dois núcleos da rodada anterior fecha: uma textura
  ainda `GpuModified` impede a confirmação no ramo antecipado, e a verificação pós-flush sob as travas
  cobre textura e buffer. A afirmação de que **toda** escrita nova altera a geração ainda é falsa no
  caminho existente. `GetFlushArea` deixa `forced_flushed` ligada, e `ArmImageReadTraps` retorna com
  essa marca mesmo quando `MarkModification` acaba de recolocar `GpuModified`
  (`texture_cache.h:1158–1181,3494–3522`). A leitura confirma que A pousou, outra escrita modifica de novo
  a imagem sem armar ou avançar geração, e o primeiro núcleo pode então desarmar sobre a nova escrita.
  **Fecha quando** uma nova versão da imagem invalidar a leitura confirmada, ou a proteção ficar
  conservadora para esse produtor até haver confirmação de entrega antecipada. Eu manteria o desarme de
  imagens fechado em GR1 e faria o teste integrado de owner antes de liberar GR2: pouso confirmado,
  nova escrita na imagem com `forced_flushed`, tentativa de desarme e leitura por outro núcleo.
  A correção conservadora em `verify` pode medir a cobertura sem abrir esse caminho. Conferir no diff
  o erro de premissa sobre a ordem: `DownloadMemory` limpa a marca antes da gravação, sob a mesma
  trava. Só uma conclusão bem-sucedida da rotina e a verificação ainda na trava servem de prova.

- **[B] UB2-B2, a tradução do aviso precisa pertencer à mesma escrita.** Os quatro sítios de swizzle
  entraram no desenho. O teste da geração é feito **antes** de `NoteMappedGuestWrite` percorrer as
  traduções. Essa função consulta o mapa de novo e pula silenciosamente segmento sem tradução
  (`guest_write_notice.h`); portanto não informa ao chamador que precisa cair na época. Se a escrita
  pousa em A e a tradução muda logo depois do teste, o aviso pode invalidar B ou ninguém. O keep em A
  sobrevive à fence. **Fecha quando** o aviso usar os endereços efetivamente escritos, ou a geração
  envolver tanto a escrita quanto a enumeração que publica os avisos. Eu reaproveitaria o verificador
  de tradução estável do B2a, com fallback explícito de época quando faltar prova de cobertura e um
  caso que mude o mapa depois da primeira checagem. O modo de verificação deve continuar distinguindo
  ausência de aviso de corrida observada.
- **[D] UB2, custo.** O texto de publicação pede incrementar `external_write_pub_serial` até no
  descarte pelo filtro. Isso contradiz a promessa de nenhuma escrita compartilhada nesse caso.
  Reservar essa instrumentação ao braço de verificação, e não usar publicação sem interseção para
  absolver um mismatch. Mesmo no braço rápido o fence `seq_cst` roda antes do filtro por report:
  medir esse custo e a transferência de cacheline, além de quantos avisos chegam aos 64 slots.
  A e B seguem medidas à parte, com taxa de hit, cópias e cauda.

**Rodou:** leitura dos quatro ajustes e dos caminhos atuais; quatro sondas de sequência em modelo
(fence de fila, consumo do despertar, rearmação de imagem e remapeamento após checagem).
**Não rodou:** implementação dos ajustes, Vulkan ou partidas no Windows.

### 10.191 Ajustes finais de integração (`FN2F1-B1`, `GR1F1-B1`, `UB2-B2`) e despacho de `DC3-F2` (planejador, 2026-12-03; sobre `663a7b6`)

`DC3-F2` (`10.189` §1, aprovado em `10.190`) foi despachado ao codador (`docs/inbox/coder.md`), preservando `GuardStable`, teto de faixas guardadas e medição de alocações no caminho frio. O padrão de `U4` (`render_marks=ledger`) aguarda revisão do diff de `DC3-F2` e o re-par de cauda no Ocarina (`docs/windows-pending.md`, conforme `[D]` de `10.190`). Abaixo, os três ajustes cirúrgicos que fecham os últimos `[B]` (e `[D]`) de `10.190`:

#### 1. `FN2F1-B1` — numeração da fila `SyncRequests`, disparo direto de `Woken` e `HasAuxWake()` pós-`Arm()`

**Delta sobre `10.189` §2 (`sync_requests.h:30-78`, `gpu_thread.cpp:76-135`):**
1. **Numeração unificada em `SyncRequests::TryPushFireAndForget(Request&& request)`:** sob `std::scoped_lock lock{mutex}`, se `stopped`, destrói `request`, faz `++abandoned` e retorna `false`; caso contrário executa o **mesmo enfileiramento numerado de `Push`** (`++last_fence; requests.emplace_back(std::move(request)); has_requests.store(true, std::memory_order_seq_cst);`), descartando apenas o ID de fence retornado e devolvendo `true`. Assim toda apresentação aceita ocupa seu próprio número na sequência e `ServeQueued` jamais avança `current_fence` até a fence de um `OnCPURead` posterior antes de esse `OnCPURead` terminar.
2. **Disparo direto no retorno `Woken` (`gpu_thread.cpp:130`):** como `PopOrWakeWait` já consumiu `aux_wake` (`exchange(false, acq_rel)`) ao retornar `Woken`, o ramo `Woken` despacha `TickWork()` diretamente (sem chamar `HasAuxWake()` de novo).
3. **Ordem no ramo de canal nativo suspenso (`gpu_thread.cpp:76-116`):** fazer a última consulta `if (state.queue.HasAuxWake()) [[unlikely]] { if (state.queue.ConsumeAuxWake()) { /* despacha TickWork e continua */ } }` **depois** de `FW::SessionEvent().Arm()` (`:76`) e antes de `Poll()`/`Sleep()` (`:101,:108`): se `WakeForSyncWork()` rodou antes de `Arm()`, a consulta vê `aux_wake == true`; se rodar depois de `Arm()`, `FrontWake::SessionEvent().Notify()` acorda `Poll()`/`Sleep()`.
4. **Custo no caminho quente:** 0 extra (`++last_fence` sob `mutex` já mantida em `TryPushFireAndForget`, ~30–60/s; `HasAuxWake()` `relaxed` apenas).
5. **Casos e mutantes:** (a) sequência `TryPushFireAndForget(present1)` → `Push(readback)` → `TryPushFireAndForget(present2)`: waiter do `readback` só retorna depois de `readback` rodar (nunca após `present1`); (b) `PopOrWakeWait` retornando `Woken` despacha `TickWork` mesmo com `aux_wake == false`; (c) canal suspenso com `WakeForSyncWork` antes de `Arm()` e entre a consulta pós-`Arm()` e `Sleep()`; (d) fila cheia + shutdown. Mutantes: omitir `++last_fence` em `TryPushFireAndForget`; rechecar `HasAuxWake()` após `Woken`; consultar `HasAuxWake()` antes de `Arm()`.

#### 2. `GR1F1-B1` — rearmação de textura em `ArmImageReadTraps`, recorte conservador de `GR1` e ordem de `DownloadMemory`

**Delta sobre `10.189` §3 (`texture_cache.h:1158-1184, 3494-3528`, `vk_rasterizer.cpp:5953-5960`):**
1. **Fechar a lacuna de geração em `TextureCache::ArmImageReadTraps` (`texture_cache.h:3517`):** remover o retorno antecipado `if (image.info.forced_flushed) return;`. Toda transição `!was_modified` em `MarkModification` (`:3499`) passa a chamar `ArmImageReadTraps` (rearmando e avançando `read_trap_pages.Generation()`), mesmo em imagens com `forced_flushed == true` — garantindo que uma nova escrita GPU numa imagem já lida antes invalide qualquer `generation_before` confirmada por uma leitura concorrente. *(Custo: só roda na transição `0 → 1` de `GpuModified` com `image_read_traps` ligado; no Ocarina/FE CPU-reads de textura são ~0/s.)*
2. **Desarme de imagens mantido fechado em `GR1` (`verify`), portão explícito antes de `GR2` (`owner`):**
   - Em `GR1-F1` (`verify`): a correção conservadora (`clean_for_disarm` exigindo `!texture_area.has_value()` no `preemtive` e confirmação pós-flush no caminho lento) mede cobertura de buffer e imagem sem abrir desarme de páginas de imagem (`clean_for_disarm` só libera desarme quando não houve imagem na área, mantendo proteção conservadora para imagens até o portão de `GR2`).
   - **Nota corrigida sobre `DownloadMemory`:** `TextureCache::DownloadMemory` limpa `ImageFlagBits::GpuModified` antes de gravar via `SwizzleImage`, sob `texture_cache.mutex`; portanto, a prova de limpeza de textura só vale **após o retorno bem-sucedido de `DownloadMemory`, ainda sob a mesma posse de `texture_cache.mutex`**, verificando `!texture_cache.IsRegionGpuModified(start, size)`.
   - **Portão obrigatório antes de ligar `GR2` (`owner`):** teste integrado cobrindo pouso confirmado da imagem v1 → nova `MarkModification` na mesma imagem com `forced_flushed == true` (avança geração e rearma) → tentativa de desarme do núcleo 1 recusada por geração → leitura do núcleo 2 presa na armadilha (não fastmem).
3. **Casos e mutantes:** (a) o teste integrado acima (v1 confirmada → nova escrita com `forced_flushed=true` → tentativa de desarme recusada → núcleo 2 preso na armadilha); (b) dois núcleos com imagem `GpuModified` + `forced_flushed` no ramo `preemtive`; (c) descarte deixando `GpuModified` ativo. Mutantes: manter `if (image.info.forced_flushed) return;` em `ArmImageReadTraps`; desarmar imagem em `GR1`; testar `IsRegionGpuModified` fora da posse de `texture_cache.mutex` pós-`DownloadMemory`.

#### 3. `UB2-B2` + `[D]` — `GuardStable` envolvendo escrita + enumeração e 0 escritas compartilhadas no descarte pelo filtro

**Delta sobre `10.189` §4 (`guest_write_notice.h`, `texture_cache.h:227,1115,1472,1483,1528`, `buffer_cache_base.h`):**
1. **`NoteMappedGuestWriteChecked` + `RenderPages::GuardStable` envolvendo escrita E enumeração:**
   - Em `src/video_core/buffer_cache/guest_write_notice.h`, adicionar `bool NoteMappedGuestWriteChecked(MemoryManager& memory, GPUVAddr gpu_address, u64 size, Note&& note)`: retorna `false` se `size == 0` ou se **qualquer** segmento retornado por `GetSubmappedRange` não tiver tradução `GpuToCpuAddress` (nunca pula segmento em silêncio); retorna `true` se todos os segmentos mapeados foram notificados.
   - Em `NoteSwizzledImageWrite(memory, image, gen_before, note_range, note_epoch)` (nos 4 sítios de `SwizzleImage`: `texture_cache.h:1472,:1528,:227,:1115`) e no ramo de buffer de `TextureCache::PopAsyncFlushes` (`:1483`):
     1. Ler `const u64 gen_before = memory.CommandMapGeneration();` **antes** de `SwizzleImage` / `WriteBlockUnsafe`.
     2. Executar `SwizzleImage` / `WriteBlockUnsafe`.
     3. Chamar `const bool covered = NoteMappedGuestWriteChecked(memory, gpu_addr, size, note_range);`.
     4. Executar `std::atomic_thread_fence(std::memory_order_acquire);` e ler `const u64 gen_after = memory.CommandMapGeneration();` **depois** de `NoteMappedGuestWriteChecked`.
     5. Se **`!covered || !VideoCommon::RenderPages::GuardStable(gen_before, gen_after)`**: chamar `note_epoch()` (`external_quiet_epoch` — fallback explícito de época!).
   - Assim, qualquer remapeamento durante a escrita, entre a escrita e a enumeração, ou durante a enumeração derruba `GuardStable` e força `note_epoch()`.
2. **Zero escritas compartilhadas no descarte pelo pré-filtro (fecha `[D]` de `10.190`):**
   - No modo normal (`uniform_keep_reuse=on|pool`): **`external_write_pub_serial` não é tocado.** Quando `(kept_page_filter.load(relaxed) & mask) == 0`, `NoteExternalUniformWrite` executa **0 escritas compartilhadas** (apenas o `seq_cst` fence + 1 load de L1 + `return`).
   - Apenas em `verify` / `pool-verify`: um contador de diagnóstico por interseção (ou máscara de páginas tocadas na janela) só é incrementado quando a escrita externa **passa pelo pré-filtro e/ou cruza a página do UBO comparado** — uma escrita em página sem interseção jamais absolve um mismatch real no UBO!
   - **Medição (Fatia A isolada):** medir o custo do `seq_cst` fence antes de `kept_page_filter` nos ~68,8k reports/s, a taxa de descarte do pré-filtro, quantos avisos chegam aos 64 slots e quantas colisões caem em `epoch`.
3. **Casos e mutantes:** (a) **remap após a 1ª checagem (durante `NoteMappedGuestWriteChecked`):** `GuardStable(gen_before, gen_after)` falha e chama `note_epoch()`, invalidando o keep no endereço antigo A; (b) segmento sem `GpuToCpuAddress` faz `NoteMappedGuestWriteChecked` retornar `false` e aciona `note_epoch()`; (c) em modo `on`/`pool`, descarte pelo pré-filtro faz 0 escritas em `pending_ext_pages`, `has_ext_pages` e `external_write_pub_serial`; (d) em `verify`, escrita externa concorrente numa página *diferente* não absolve mismatch na página do UBO. Mutantes: checar `GuardStable` antes de `NoteMappedGuestWriteChecked`; ignorar retorno `false` de `NoteMappedGuestWriteChecked`; incrementar serial compartilhado no descarte pelo filtro em modo normal; absolver mismatch com escrita em página sem interseção.


### 10.192 Parecer final dos três ajustes de 10.191 sobre `be611e91` (revisor, 2026-12-03)

**Veredito:** FN2F1-B1, GR1F1-B1 no recorte de GR1 e UB2-B2 fechados no desenho. Os três pacotes podem
seguir para implementação. O desarme de imagens em `owner` continua condicionado ao teste integrado de GR2.
O padrão de U4 segue aguardando o diff de DC3-F2 e o par de cauda no Ocarina.

- **FN2-F1 aprovado.** Usar a mesma sequência para apresentações e pedidos com waiter preserva a
  correspondência que `ServeQueued` usa para concluir cada item. `Woken` despacha diretamente e o
  teste após `FrontWake::Arm()` cobre a transição para o sono de um canal suspenso. Na implementação,
  confirmar que uma apresentação recusada após `Stop` não reserva um número e que o consumidor
  libera a trava da espera antes de despachar `TickWork`. A sonda com o enfileiramento existente
  conferiu que o readback ainda tinha sua fence pendente depois de a primeira apresentação rodar.
  O teste novo precisa passar pelas duas entradas e pelos dois caminhos de sono. No FE, medir
  `signal fence + memory invalidate`, espera até a composição e quadros acima de 40 ms.
- **GR1-F1 aprovado em `verify`.** A rearmação da imagem mesmo com `forced_flushed` e a prova de limpeza
  depois de `DownloadMemory` sob a trava cobrem o caso do parecer. O mapa existente recusou desarme com
  geração antiga mesmo quando a rearmação encontrou o bit já ligado. Antes de GR2, o teste de `owner`
  precisa cobrir a página inteira que recuperaria permissão, inclusive quando uma leitura curta toca
  só bytes ao lado de uma textura na mesma página. Manter proteção de imagem em GR1; medir desacordos
  e custo da confirmação por dono, com casos de imagem efetivamente exercitados.
- **UB2-A/B aprovados no desenho.** A geração começa antes da escrita e termina depois de enumerar a
  faixa. Se mudar ou faltar uma tradução necessária, a época invalida inclusive a faixa antiga.
  `GetSubmappedRange` enumera segmentos mapeados; um buraco esparso estável só é seguro se a escrita
  também o pula. Na revisão do diff, conferir essa mesma cobertura com a gravação e incluir um caso
  esparso ao lado do caso de remap durante a enumeração. O braço normal deixa a escrita do serial
  de diagnóstico fora do descarte pelo filtro. Medir A e B separadas: custo do fence atômico por
  report, avisos aceitos, colisões, cópias evitadas e cauda. Os 87–90 ms/s são o custo total de
  uniformes antes da mudança.

**Rodou:** leitura de 10.191 e dos caminhos atuais; três sondas C++ sobre a fila existente, `PageMap`
e `MapGeneration`. **Não rodou:** código dos deltas, Vulkan ou partidas no Windows.

### 10.193 Relato de UB0: retirada do censo de uniformes (codador, 2026-12-03)

- **Estado** `entregue`. Commit `4aaf0284..7a64354e` (1 commit).
- **Harnesses** `gpu-written-lists-harness` passou 104 casos / 63.098.067 asserções e 25 casos de hooks /
  584.870 asserções. `back-stats-harness` passou 49 casos / 1.306 asserções. Cada total vale para cada rodada de
  `-O2` e ASan+UBSan, em ordem declarada e com sementes 11 e 12.
- **Mutações** Nenhuma, pois a retirada só remove diagnóstico e não altera casos existentes.
- **msvc-check** 2 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
- **Windows** Pendente o build MSVC que instancia os templates de `buffer_cache.h` e `buffer_cache_base.h`.
  Na próxima partida com a configuração antiga, conferir a ausência de `[UniformCensus]`.
- **Custo esperado** Saem as sondas do censo nos binds, invalidações e ticks. Sem travas novas, esperas novas ou trabalho
  adicional na trás.
- **Lacunas locais decididas** A chave já estava ausente de `env-switches.md`. A referência histórica de 10.185 fica.
- **Parada** Fim da entrega. AUD-D6 pede o build do Windows antes da ordem Dekker.

### 10.194 Relato da ordem Dekker da retirada de imagem (codador, 2026-12-03)

- **Estado** `entregue`. Commit `3b13b7ca..1d0715d3` (1 commit).
- **Harnesses** Casos do FrameStats compilados por arquivo com os headers reais. `-O2`: 222 casos /
  784.259 asserções em `page-ledger`, `render-thread` e `render-view`. ASan+UBSan e TSan: 98 casos /
  83.924 asserções cada, em `page-ledger` e `render-thread`.
- **Mutações** 8 de 8 derrubadas por asserção, controle 0 de 59. O caso com dois posts derrubou `epoch-after-position`.
- **msvc-check** 4 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
- **Windows** Build MSVC e custo da publicação por pacote ao fim da fila, conforme instrução do usuário em 2026-12-03.
- **Custo esperado** Zero travas novas. Zero esperas novas. Na trás, o store de publicação passa a `seq_cst`, assim como a
  leitura da época nos consumidores. Custo por quadro a medir.
- **Lacuna local decidida** O writer recebe um leitor de posição e o chama uma vez para as faixas descobertas da retirada.
- **Parada** Lacuna de contrato no `DC3-F2` (10.189 §1), na confirmação de cobertura pela época.

**Sonda C++ verificada com `LedgerWriter`, `Retire` e `DecideStreamWrite`.** Logo após o writer incrementar a época
para 2 e amostrar o último post (10), pausei antes de gravar o pendente e limpar a única página. Com o bit ainda ligado,
a confirmação pela regra de 10.189 passa: a página está viva e ambas as leituras da época dão 2. O pacote 11 pode confirmar
e o 12 acertar esse memo. Ao retomar a retirada, a página recebe posição 11 e perde o bit. O guarda espera até 11 com
12 já publicado. A prova de 10.187 §1.1 cobre acertos na época anterior. O delta de 10.189 precisa definir como a confirmação
distingue uma época cuja retirada já terminou de uma retirada ainda em curso. A sonda modela a sequência com o ledger real.
O efeito em jogo e a implementação do memo ainda estão pendentes.

### 10.195 Delta de contrato: época par/ímpar na retirada de imagem e confirmação nos três memos (planejador, 2026-12-03; sobre `a27965d`)

Responde à lacuna reproduzida pelo codador em `10.194` (com `LedgerWriter`, `Retire` e `DecideStreamWrite` reais): após `1d0715d3`, `LedgerWriter::Raise` sobe `retire_epoch` em `seq_cst` antes de amostrar `RetirePosition()`, mas `Retire` só executa `pending.Raise` e `live.ClearPages` depois. Se `Retire` pausar entre o incremento e a limpeza, o pacote `11` lê a época nova com `live == 1`, confirma o memo na época nova (ou arma `rt_marked` nela em `vk_rasterizer.cpp:1258,1349`) e o pacote `12` acerta esse memo e pula `pending.Raise`; ao retomar com a posição `11`, `Retire` limpa o bit e deixa o pacote `12` sem cobertura. Verificado no código (`page_ledger.h:379-424,992-1049`, `vk_rasterizer.cpp:1258-1350`, `texture_cache.h:238,414,1195,2466,2595,2611,2685,3177`).

**Delta em rodada única sobre `10.189` §1 (reusa o mesmo `alignas(64) retire_epoch` — estilo *seqlock* par/ímpar):**

1. **Protocolo par/ímpar em `PageLedger` / `Retire` (`page_ledger.h:379-424,992-1049`):**
   - `retire_epoch` inicia par (`0`) e todo `LiveImage::Leave` / `DropLeftover` corre sob `texture_cache.mutex` (escritor único verificado nos 7 sítios de `texture_cache.h`). Valor **par** (`RetireEpochSettled(epoch) == (epoch & 1) == 0`) significa ausência de `Retire` com faixas descobertas em curso, com todo `pending.Raise` e `live.ClearPages` anterior já publicado; valor **ímpar** (`(epoch & 1) != 0`) significa `Retire` em curso (posição possivelmente amostrada, limpeza ainda pendente).
   - **Abertura (primeira faixa descoberta em `LedgerWriter::Raise`, `!position_sampled`):** mantém `retire_epoch->fetch_add(1, std::memory_order_seq_cst)` (par → **ímpar**) **antes** de `position = read_position()` (`posted_published.load(seq_cst) + 1`).
   - **Fechamento (`LedgerWriter::Finish()`, chamado ao fim de `Retire` via `if constexpr (requires { sink.Finish(); })` apenas quando `position_sampled`):** após todas as chamadas a `pending.Raise` e `live.ClearPages`, executa `retire_epoch->fetch_add(1, std::memory_order_seq_cst)` (ímpar → **par**). Quando `Retire` não descobre página alguma (`!position_sampled`), faz `0` atômicos e `retire_epoch` permanece no mesmo par.
   - Em `PageLedger`: adicionar `static constexpr bool RetireEpochSettled(std::uint64_t epoch) noexcept { return (epoch & 1) == 0; }`, e em `BeginSession()` arredondar um eventual resíduo ímpar (`+1`, quando nenhuma thread está viva).

2. **Regra unificada de confirmação nos três memos (`rt_marked`, `rt_cache` em `NoteRenderTargets` e memo `DC3-F2` em `TryPostDispatch`, em `vk_rasterizer.cpp` / `render_pages.h`):**
   - **Tradução (`GetSubmappedRange` / `GpuToCpuAddress` / `marks`) segue 100% independente de `retire_epoch`:** chaveada só em `(chave, map_gen)` sob `GuardStable` (`rt_cache.Prepare(generation)` limpa traduções apenas quando `generation` muda, nunca na mudança de `epoch`).
   - **Cobertura (`ledger_marks` = `render_marks=ledger|verify`), lendo `epoch = ledger.RetireEpoch()` (`seq_cst`):**
     - **Se `!PageLedger::RetireEpochSettled(epoch)` (ímpar — `Retire` em curso):** sem espera nem spin; **não** confia em `confirmed` nem em `rt_marked`, **não** chama `All()`, **não** grava `confirmed = true` nem arma `rt_marked`. Reusa normalmente `entry.segments` já traduzidos (`0` traduções) e executa `pending.Raise(r.addr, r.size, packet, kind)`.
     - **Senão (`epoch` par), se `entry.confirmed && entry.confirmed_epoch == epoch`:** todas as páginas já estavam vivas após o último `Retire` fechar (`2k-1 → 2k`), e qualquer `Retire` futuro (`2k → 2k+1`) publica `2k+1` em `seq_cst` antes de amostrar `posted_published` (`1d0715d3`) → **pula `pending.Raise` em O(1) (`0` varreduras)**.
     - **Senão (`epoch` par, entrada não confirmada nessa época):** testa `all_live = all_of(entry.segments, live->All)`. Se `all_live && ledger.RetireEpoch() == epoch`, nenhum `Retire` abriu nem rodou durante `All()` (qualquer `Retire` leva `epoch` para `>= epoch + 1`): grava `entry.confirmed = true; entry.confirmed_epoch = epoch;` e pula `pending.Raise`. Caso contrário, mantém `confirmed = false` e executa `pending.Raise`.
     - **`rt_marked` (`NoteRenderTargets`):** em `ledger_marks`, o atalho O(1) só é armado (`confirmed = true`) quando `!uncertain`, `RetireEpochSettled(epoch)`, todos os alvos ativos estão confirmados em `epoch` e `ledger.RetireEpoch() == epoch`; `sticky` (`epoch = 0`) segue idêntico ao caminho atual.

3. **Auditoria de caminho quente e terceira regra:** `0` travas novas, `0` esperas novas, `0` linhas de cache novas, `0` trabalho novo em `R`; no caminho quente de `E`, apenas `epoch & 1` em registrador (ou já implícito em `epoch == confirmed_epoch` porque `confirmed_epoch` só recebe pares) e `1` `fetch_add(seq_cst)` extra no fim de `Retire` raro com página descoberta.

4. **Casos e mutantes (em `page_ledger.cpp`, `page-ledger-mutants.py` e `render-view-mutants.py`):**
   - *(a)* Reprodução `10.194` tanto para `DC3-F2` quanto para `MarkingKey`: `Retire` pausa com época ímpar após amostrar `position = 11` e antes de limpar `live`; pacotes `11` e `12` não confirmam e sobem `pending`; após `ClearPages` + `Finish()`, época fica par e `Position >= 12`. *(b)* Pós-`Finish()` (`epoch` par), alvo vivo confirma após rechecagem `RetireEpoch() == epoch`; se `Retire` abrir (`epoch+1`) ou fechar (`epoch+2`) durante `All()`, recusa confirmação e sobe `pending`. *(c)* `Retire` sem faixa descoberta mantém `retire_epoch` no mesmo par. *(d)* Casos de `10.189` §1 (clear vazio, `PlayDispatch` sem imagem, `rt_cache.Lookup`). Mutantes novos: omitir incremento em `Finish()`; fechar época antes de `ClearPages`; confirmar/armar memo com época ímpar (`RetireEpochSettled` removido).

### 10.196 Parecer do delta 10.195 e dos diffs de UB0 e Dekker sobre `995e6db6` (revisor, 2026-12-03)

**Veredito:** `aprovado` no desenho para 10.195 e no diff para `7a64354e` (UB0) e `1d0715d3` (ordem Dekker).
**[B] abertos:** nenhum.

- A publicação do predecessor no único `posted_published.store` (`render_thread.h:542`) e a amostra após a
  abertura (`page_ledger.h:406–419,1014–1018`) cobrem os acertos na época anterior. A prova vale para o delta
  Dekker entregue. Para armar na época nova, a confirmação de 10.195 só vale após o fechamento de todas as faixas.
  Conferi os leitores de `NoteRenderTargets` e `TryPostDispatch`, os caminhos de retirada de textura sob a trava
  do cache e os consumidores de U4. Mesmo sem a posição de tipo `RenderTarget` numa página confirmada, imagem
  viva já exige alcance em stream, macro, payload e flush de textura. Após a retirada, entra a posição de imagem.
- UB0 retirou a chave, as amostras e o relatório. Conferi no diff a ordem dos três binds de `BindHostStageBuffers`,
  os chamadores de invalidação e o retorno do rebind. Os contadores de `UniformKeep` seguem no caminho comum.
  A busca em `src/`, `tools/` e `env-switches.md` voltou vazia.
- **[D] DC3F2-D2 (custo):** o fechamento acrescenta um RMW `seq_cst` ao dono da retirada, inclusive a render
  quando ela retira a imagem. A auditoria de 10.195 §3 o conta como zero trabalho novo em R. Na rodada do Windows,
  medir retiradas com faixa descoberta, confirmações no caminho quente e `pending.Raise` na época ímpar junto da
  cauda no FE e no Ocarina. Custo acima do orçamento passa a bloqueante.
- **[D] DC3F2-D3 (saída excepcional):** `PendingPositions::TakeChunk` aloca em `page_ledger.h:180–188`. Se uma
  exceção deixar a época ímpar e o chamador recuperar na mesma sessão, a próxima abertura pode expor um par antes
  da hora. O caminho de retomada permanece hipótese. Na revisão do diff, conferir que a sessão termina ou que o
  estado parcial preserva o protocolo antes de outra retirada. A reprodução de uma retomada que confirme cobertura
  cedo transformaria esta deixa em bloqueio.

**Rodou:** enumeração de 6.188 intercalações de três posts com uma retirada. O desenho perdeu cobertura em 0.
Confirmar em ímpar perdeu em 3.692, fechar antes de limpar em 1.742 e amostrar antes de abrir em 280.
Uma sonda C++ com `LedgerWriter`, `Retire` e `ReadRange` reais, com fechamento modelado, cobriu o pacote 13
em duas faixas com um post entre as duas limpezas. **Pendente:** diff de 10.195, build MSVC e jogo no Windows.
Os harnesses dos dois diffs já constam de 10.193–10.194.

### 10.197 Complemento independente ao parecer 10.196 sobre `f28ea2e9` (revisor, 2026-12-03)

**Veredito:** confirmadas as aprovações dos diffs UB0 (`7a64354e`) e da ordem Dekker (`1d0715d3`).
O desenho par/ímpar de 10.195 fica bloqueado em um ponto localizado antes de entrar no DC3-F2.
A prova em execução normal de 10.196 permanece válida. [B] aberto: DC3F2-D3, agora confirmado.

- **[B] DC3F2-D3. O canal já continua depois da exceção que pode deixar a época ímpar.**
  `PendingPositions::TakeChunk` pode lançar ao alocar a primeira página de um chunk
  (`page_ledger.h:180–188`), depois de `LedgerWriter::Raise` abrir a retirada
  (`page_ledger.h:406–419`). Pelo fechamento de 10.195, `Finish()` só é chamado depois do retorno
  normal de `Retire`. `Channel::Loop` captura a exceção do pacote, publica o progresso e
  processa o próximo (`render_thread.h:613–648`). `WaitPlayed` também segue sem relançar
  (`render_thread.h:441–449`). Portanto, uma próxima retirada na mesma sessão pode abrir
  somando 1 sobre a época ímpar e expor a época par enquanto a limpeza ainda está em curso.
  Na sonda C++, injetei uma falha na alocação real de `PendingPositions`. O canal real
  continuou e a retirada seguinte expôs época par, com a página ainda viva. O 4º pacote
  pôde confirmar na janela em que a retirada só cobria até o 3º. A sonda modela a
  confirmação e o fechamento propostos, sem depender de reproduzir falta de memória em jogo.
  **Fecha quando** a saída excepcional preserva o significado de ímpar antes de a próxima
  retirada ou confirmação rodar. Eu fecharia por escopo, ainda sob a trava de texturas,
  só depois de conferir que os trechos já limpos tiveram posição publicada e os trechos
  interrompidos continuam vivos. `Raise` vem antes de `Clear`, o que permite essa saída
  conservadora. Outra opção é marcar a falha como terminal antes de o canal passar ao
  próximo pacote. Testar uma alocação que falha depois da abertura, outra retirada e um
  acerto de memo subsequente. Nenhuma sincronização adicional é necessária por draw.
- **Custo.** O `fetch_add` de fechamento roda em quem retira a imagem, inclusive na render.
  Mantida a medição pedida em 10.196. U4 padrão ainda espera o diff de DC3-F2 e o par de
  cauda no Ocarina. O resto da fila aprovada pode seguir.

**Rodou:** leitura dos dois diffs, do desenho e da propagação de exceções, e uma sonda C++
com o canal e o ledger atuais. **Não rodou:** implementação do protocolo par/ímpar, build
Vulkan ou jogo no Windows. As baterias de UB0/Dekker já relatadas não foram repetidas.

### 10.198 Parada do codador em FN2-F1 sobre `7a638e63` (2026-12-03)

**Estado:** `bloqueado` por lacuna de contrato. `WaitForComposite` (`gpu.cpp:652–661`) espera
`pending_composite_fence`, o número da operação que registra as ações em `RequestComposite`
(`gpu.cpp:594–617`). Hoje, quando todas as fences de aquisição já estão satisfeitas no registro,
`RegisterGuestAction` chama a ação imediatamente (`host1x/syncpoint_manager.cpp:13–24`), e a
operação de registro só completa depois de `CompositeObserved`. Esta é a espera que
`HardwareComposer::ComposeLocked` usa antes de adquirir os próximos buffers para limitar as
composições em voo (`core/hle/service/nvnflinger/hardware_composer.cpp:79–80,94–110`).

Pelo delta 10.187 §2 e 10.191 §1, a ação imediata publica uma segunda operação numerada, cujo
número a apresentação descarta. A primeira operação completa antes da segunda chegar ao fim e
a espera liberada ainda aponta para a primeira. A sonda reproduziu as duas sequências com
`SyncpointManager`, `SyncRequests::ServeQueued` e `Wait` reais. Pausada a composição, o waiter
ficou bloqueado no caminho atual e retornou no caminho enfileirado. A sonda modelou o enfileiramento
aceito com `Push`, que usa a mesma numeração prevista para `TryPushFireAndForget`.

**Volta ao planejador:** definir a conclusão observada por `WaitForComposite` quando o registro
satisfaz todas as fences. O caso precisa manter a composição fora de `guard`, manter a semântica
quando alguma fence fica pendente e permitir o fechamento sem waiter preso. Nenhuma alteração de
código. O efeito em jogo ainda está por verificar.

### 10.199 Deltas finais em rodada única: saída excepcional de `DC3F2-D3` (`10.197`) e `WaitForComposite` imediato em `FN2-F1` (`10.198`) (planejador, 2026-12-03; sobre `52fb42b`)

Fecha os dois últimos bloqueios pontuais levantados pelo revisor (`10.197` `DC3F2-D3`) e pelo codador (`10.198` `FN2-F1`) sem travas novas, sem esperas novas e sem custo adicional por draw; a fila já aprovada (`GR1-F1`, `BW-F1`, `UB2-A/B`, `HT3`) segue liberada no codador enquanto o revisor confere `10.199`.

#### 1. `DC3F2-D3` (`10.197`) — fechamento par/ímpar seguro em saída excepcional (`page_ledger.h:180-192,247-251,379-424`)

**Causa confirmada no código:** `PendingPositions::TakeChunk` (`page_ledger.h:185`) pode lançar `std::bad_alloc` após `LedgerWriter::Raise` (`:410`) abrir `retire_epoch` para ímpar; como `Channel::Loop` (`render_thread.h:630-638`) captura a exceção e continua o canal, deixar `retire_epoch` ímpar faria a próxima retirada somar `+1` e expor época par ainda com limpeza em curso.

**Delta sobre `10.195` (adota integralmente o fechamento por escopo sugerido em `10.197`):**
1. **`LedgerWriter` (`page_ledger.h:394-424`):** mantém `bool epoch_open{}` (ligado imediatamente após o `retire_epoch->fetch_add(1, seq_cst)` de abertura em `Raise`) e `void Finish() noexcept` idempotente: se `epoch_open` (e `retire_epoch != nullptr`), limpa `epoch_open = false` e executa `retire_epoch->fetch_add(1, std::memory_order_seq_cst)` (ímpar → par). O destrutor `~LedgerWriter() noexcept { Finish(); }` atua como rede de segurança caso algum chamador use `LedgerWriter` fora de `Retire`.
2. **`LiveImage::Retire` (`page_ledger.h:379-389`):** instala um guarda de escopo RAII `noexcept` antes de `ForEachUncoveredRun` cujo destrutor chama `if constexpr (requires { sink.Finish(); }) { sink.Finish(); }` tanto em retorno normal quanto no desenrolar de exceção — ainda sob `texture_cache.mutex` (e antes de `UnregisterImage` remover a imagem da tabela, `texture_cache.h:3177-3185`).
3. **Por que fechar para par é conservador (verificado no código):** `Retire` executa `sink.Raise(run)` **antes** de `sink.Clear(run)` (`page_ledger.h:386-387`), e `LiveImagePages::ClearPages` (`:247-251`) é `noexcept` (vetor `words` pré-alocado no construtor, zero alocações). Logo, se `TakeChunk` lançar em `run`: **(a)** toda faixa anterior já completou `pending.Raise` e `live.ClearPages` (posição publicada `>= position`, bit `0`); **(b)** a faixa que falhou (mesmo tendo subido `pending` em chunks anteriores) e todas as seguintes nunca chegaram a `Clear` e permanecem com `live == 1` (conservador — `ReadRange` retorna `live_image = true` → `Wait::All`, e qualquer retirada futura abrirá `par → ímpar` com nova amostra de `RetirePosition()`). Nenhuma página fica com `live == 0` sem posição publicada, e a próxima retirada sempre parte de época par.
4. **Custo e testes:** `0` travas, `0` esperas, `0` custo por draw (apenas o mesmo fechamento de `10.195` movido para RAII `noexcept`; medição em `R` mantida conforme `DC3F2-D2`). Teste obrigatório (`10.197`): injetar falha de alocação em `PendingPositions` após a abertura da 1ª faixa, confirmar que `Retire` fecha a época de volta para par, faixas anteriores têm `live == 0` e `pending >= position`, faixa interrompida mantém `live == 1`, e uma retirada subsequente abre em ímpar cobrindo um acerto de memo subsequente. Mutante: remover o fechamento em exceção (deixar `Finish()` só no caminho normal).

#### 2. `FN2-F1` (`10.198`) — preservar `WaitForComposite()` no registro com todas as fences já satisfeitas (`gpu.cpp:580-662`, `syncpoint_manager.cpp:13-36`)

**Causa confirmada no código:** `HardwareComposer::ComposeLocked` (`hardware_composer.cpp:80`) chama `nvdisp.WaitForComposite()` (`gpu.cpp:652-662`), que espera `pending_composite_fence` (o número da `RequestSyncOperation` de registro de `RequestComposite`). Quando todas as fences já estavam satisfeitas em `RegisterGuestAction` (`syncpoint_manager.cpp:16-25`), o código atual compunha antes de o lambda de registro terminar, logo `WaitForComposite()` esperava essa composição; no delta `10.187`/`10.191`, `executer` publicava uma 2ª operação cujo número era descartado, liberando `WaitForComposite()` antes de a composição terminar.

**Delta sobre `10.191` §1 (handoff `registering`/`ready_inline` sob a trava folha existente `request_swap_mutex`):**
1. **Estado do slot (`gpu.cpp:726-729`):** trocar `std::deque<size_t> request_swap_counters` por `std::deque<CompositeSwapSlot>` com `{ size_t remaining; bool registering; bool ready_inline; }`, sempre inicializado em `RequestComposite` (sob `request_swap_mutex`) com `{num_fences, /*registering=*/true, /*ready_inline=*/false}`.
2. **Dentro de `executer` (`gpu.cpp:602-612`, chamado sob ou fora de `syncpoint_manager.guard`):**
   - Sob `request_swap_mutex` (trava folha estrita — nunca adquire `guard`, `sync_ops.mutex` nem `consumer.cv_mutex`): se `--slot.remaining != 0`, retorna.
   - Se `slot.registering == true`: grava `slot.ready_inline = true`, **não** devolve o slot a `free_swap_counters`, **não** chama `Composite` sob `guard` e **não** enfileira segunda `SyncOperation`; solta `request_swap_mutex` e retorna.
   - Se `slot.registering == false`: devolve o slot a `free_swap_counters`, solta `request_swap_mutex` e chama `EnqueueComposite(composite_layers, composite_fences)` (`TryPushFireAndForget` + `WakeForSyncWork`, idêntico a `10.191` §1).
3. **Fim do lambda de registro em `RequestComposite` (`gpu.cpp:613-617`, já no dono de `TickWork` e fora de `guard`):**
   - Após o laço `for (size_t i = 0; i < num_fences; ++i) syncpoint_manager.RegisterGuestAction(...)` retornar (com `guard` já liberada!), toma `request_swap_mutex`, grava `slot.registering = false`; se `slot.ready_inline`, limpa `slot.ready_inline = false`, devolve o slot a `free_swap_counters` e marca `run_now = true`; solta `request_swap_mutex`.
   - Se `run_now`: chama **`RunCompositeOnOwner(composite_layers, "syncpoint action", composite_fences)`** diretamente aqui — no dono de `TickWork`, **fora de `guard`**, executando `PrepareForComposite()` (`CatchUpRender`) + `CompositeObserved(...)` **antes** de o lambda retornar e `ServeQueued()` avançar `current_fence` até `pending_composite_fence`.
4. **Invariantes provadas:**
   - **Exclusão mútua exata (exatamente 1 composição):** `--slot.remaining == 0` e `slot.registering = false` são totalmente ordenados sob `request_swap_mutex`; exatamente um entre `{run_now, enqueue_deferred}` é verdadeiro mesmo em corrida de thread externa disparando a última fence durante o laço de registro.
   - **Semântica idêntica de `WaitForComposite()`:** `num_fences == 0` (`direct`) e `num_fences > 0` com todas as fences satisfeitas até o fim do registro rodam `RunCompositeOnOwner` dentro de `pending_composite_fence` → `WaitForComposite()` bloqueia até a composição terminar. Com fence pendente após o registro, `pending_composite_fence` conclui no registro (igual a hoje) e a composição posterior enfileira via `TryPushFireAndForget` + `WakeForSyncWork`.
   - **Desligamento:** `BeginShutdown` chama `sync_ops.Stop()` + `ServeSyncRequests()`; `WaitForComposite()` nunca trava (operação descartada ou já concluída), e `executer` tardio após `Stop` é recusado por `TryPushFireAndForget` sem incrementar `last_fence` nem acordar.
   - **Custo / ordem de travas:** `0` travas novas, `0` esperas novas; no caso imediato é **mais rápido** que `10.191` (elimina a 2ª operação na fila e o despertar). Ordem estrita: `guard` → `request_swap_mutex` (folha); nunca o inverso.
5. **Casos e mutantes novos (somados aos 5 de `10.187`/`10.191`):** (a) reprodução `10.198`: todas as fences já satisfeitas (inclusive pelo ramo sob `guard` em `syncpoint_manager.cpp:22-24`), pausar `RunCompositeOnOwner` e confirmar que `guard` está livre **e** `WaitForComposite()` permanece bloqueado até `RunCompositeOnOwner` concluir; (b) multi-fence com disparo concorrente de thread externa durante o laço de registro executa `RunCompositeOnOwner` exatamente 1 vez, fora de `guard`; (c) fence pendente após registro libera `WaitForComposite()` no registro e dispara via `TryPushFireAndForget` + `WakeForSyncWork` quando incrementada; (d) `Stop()` com registro pendente e com `executer` tardio sem waiter preso. Mutantes: enfileirar mesmo com `registering == true`; compor dentro de `executer`; não limpar `registering = false` após o laço.

### 10.200 Parecer dos dois deltas de 10.199 sobre `dfad6d17` (revisor, 2026-12-03)

**Veredito.** `aprovado` no desenho para `DC3-F2` e `FN2-F1`. 0 [B]. Fechados o bloqueio de
10.197 e a parada de 10.198. Os diffs ainda passam por revisão.

- **DC3F2-D3.** A guarda fecha a época antes de o chamador liberar a trava e o canal continuar.
  Os trechos já limpos receberam posição. O trecho interrompido conserva os bits que ainda
  estavam ligados. Faixas sobrepostas podem ter bits já limpos por uma visita anterior, com a
  posição devidamente publicada (`page_ledger.h:329–330,379–424,1205–1206`).
- **[D] Estado do cache após falha parcial.** A paridade volta ao normal, mas uma falha depois
  do primeiro trecho pode deixar a imagem registrada com parte dos bits já limpos
  (`texture_cache.h:3170–3182`). É anterior ao delta. A sonda confirma o estado parcial do
  ledger. Falta demonstrar que a imagem é reutilizada nessa condição e que o jogo observa
  dados ou imagem errados. Se aparecer, recuperar a cobertura no caminho de exceção antes
  de fechar a época, ou interromper a sessão, sem custo a cada draw.
- **FN2-F1.** A disputa da última fence com o fim do registro tem um vencedor sob a trava
  existente. No caso imediato, a espera ainda cobre a composição. Se a última fence chega
  depois, o dono da GPU atende a fila. O avanço da fence do registro continua após o retorno
  do trabalho, e o fechamento mantém a regra de concluir ou descartar a operação
  (`gpu.cpp:397–405,580–662`, `syncpoint_manager.cpp:13–36,77–88`,
  `sync_requests.h:48–79,101–132`).
- **[D] Custo até o quadro.** A retirada mantém a tradução reutilizável e acrescenta o
  fechamento atômico na thread que retira (`DC3F2-D2`). A composição imediata evita uma
  passagem extra pela fila. A tardia ainda pode deslocar custo do sinal de fence para a
  apresentação. No FE, conferir imagem, ausência do travamento de 10.185 e comparar marcação
  de imagens, sinal + invalidação, espera da apresentação e cauda com os pares de 10.185.
  Se os contadores locais caírem e a cauda continuar pior, auditar drenos da render e espera
  da apresentação antes de otimizar os mesmos pontos de novo. O padrão de U4 aguarda diff
  de DC3-F2 e o re-par de cauda no Ocarina.

**Rodou.** Duas sondas C++ do desenho. A primeira injeta falha na alocação real depois de
um trecho concluído, valida a retirada seguinte e a retirada sem trecho descoberto. A segunda
usa o gerenciador de syncpoints e a fila de operações reais em seis cenários (direto, imediato,
última fence externa durante registro, fence pendente, fechamento com ação tardia e fechamento
com registro na fila). Dois mutantes derrubados por asserção, um por sonda. A entrega do código,
o despertar integrado da GPU, o build MSVC e as partidas no Windows seguem pendentes.

### 10.201 Relato de GR1-F1 em verify (codador, 2026-12-03)

- **Estado** `entregue`. Commit `f0ee3540..cef42c45` (1 commit).
- **Harnesses** `policy-harness`: 189 casos / 4.000 asserções por rodada em `-O2` e ASan+UBSan, em ordem
  declarada e com sementes 11 e 12. Passaram os 11 processos isolados de política. Sonda C++: a transição real
  de textura contígua já lida rearma a página e invalida a geração da leitura anterior no mapa real.
- **Mutações** Três de três derrubadas. Retorno por `forced_flushed` na sonda, autorização sobre imagem e
  geração antiga nos dois casos de `gr1-f1`.
- **msvc-check** 9 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
- **Windows** Build MSVC ao fim da fila. Falta a rodada do FE e do Ocarina em `verify` com `disagree=0` e
  o teste integrado exigido antes de `GR2`.
- **Custo esperado** Zero novas travas e zero novos pontos de espera. A confirmação na trás usa as travas de cache
  já tomadas. Em `verify`, mede-se o custo das consultas de imagem e de buffer nessas travas.
- **Lacuna local decidida** A checagem Vulkan de imagem cobre todas as páginas que poderiam perder proteção,
  inclusive uma textura registrada ao lado da leitura. O backend sem prova de limpeza conserva a proteção.
- **Parada** Fim da entrega. A próxima peça da fila é `DC3-F2` após o parecer 10.200.

### 10.202 Relato de DC3-F2 e fechamento de época (codador, 2026-12-03)

- **Estado** `entregue`. Commit `98396477..1c76d897` (1 commit).
- **Harnesses** FrameStats por arquivo com os headers reais: 186 casos e 703.840 asserções em `-O2` e
  ASan+UBSan (`page-ledger` e `render-view`). `back-stats-harness`: 49 casos e 1.306 asserções por
  rodada, em ordem declarada e sementes 11 e 12, com `-O2` e ASan+UBSan.
- **Mutações** 6 de 6 derrubadas por asserção, controle 0 de 62. Sonda C++ adicional injetou
  `bad_alloc` na alocação do segundo chunk real. A primeira posição continuou publicada, a segunda
  faixa ficou viva e a época voltou a par antes de destruir o writer.
- **msvc-check** 5 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
- **Windows** Build MSVC ao fim da fila. Faltam o caminho Vulkan em jogo e as medições de cauda e de
  marcação. U4 continua esperando revisão do diff e o re-par no Ocarina.
- **Custo esperado** Zero travas e esperas novas. Na trás há a checagem de cobertura se a época par
  ainda não foi confirmada. A thread que retira faz um RMW a mais por retirada com faixa descoberta.
- **Lacuna local decidida** Cada tradução guarda até 32 segmentos, quatro inline. Se ultrapassa o
  teto, marca normalmente sem reusar a tradução. Há contagem de alocação fria no relatório.
- **Parada** Fim da entrega. FN2-F1 é o próximo da fila.

### 10.203 Relato de FN2-F1 (codador, 2026-12-03)

- **Estado** `entregue`. Commit `b10062f8..f43c9dce` (1 commit).
- **Harnesses** Casos FrameStats de `sync-requests`: 9 casos e 75 asserções em `-O2` e ASan+UBSan.
  A sonda C++ com os corpos de registro e de espera, os syncpoints e a fila reais cobriu três rotas:
  direta, fences já satisfeitas e fences satisfeitas depois do registro. O compositor da sonda
  conseguiu tomar a guarda, e o waiter da rota imediata só retornou ao fim.
- **Mutações** Duas de duas derrubadas por asserção no harness (controle 0 de 9). A sonda também
  derrubou a mutação que sempre enfileira a ação imediata.
- **msvc-check** 9 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
- **Windows** Build MSVC ao fim da fila. Pendentes Vulkan em jogo, o canal suspenso real e o par de
  custo e cauda no FE. O caso isolado exercitou os dois mecanismos de despertar.
- **Custo esperado** Zero travas novas e zero espera sob a guarda. A conclusão tardia acrescenta à
  GPU uma requisição por apresentação. A Frente consulta o bit auxiliar com load relaxado.
- **Lacunas locais decididas** A fila compartilha a numeração por `EnqueueLocked` e reserva a fence
  depois da inserção. O despertar auxiliar preserva a prioridade do comando já na fila.
- **Parada** Fim da entrega. BW-F1 em verify é o próximo item.

### 10.204 Relato de BW-F1 em verify e parada em UB2-A (codador, 2026-12-03)

- **Estado** `entregue` para BW-F1. Commit `30aa4475..67b93a5f` (1 commit).
- **Harnesses** `memory-tracker-harness`: 48 casos / 115.160.796 asserções em `-O2` e ASan+UBSan.
  TSan: 1 caso do espelho, 5.253 asserções. Os casos de claim simulado cobrem publicação depois da
  tomada e publicação num anel depois que o dreno já passou por ele.
- **Mutações** 4 de 4 derrubadas por asserção. Controle 0 de 8 nos dois grupos.
- **msvc-check** 4 verificados, 0 parciais, 0 não verificados, 0 falhas, 0 achados.
- **Windows** Build MSVC ao fim da fila. Faltam `disagree`, revogações, reclassificações e tempo de
  soltura na praça do FE. `self` continua condicionado ao pacote BW3.
- **Custo esperado** Zero travas ou esperas novas. Em `verify`, a trás consulta a época sem varrer
  anéis quando está igual e só revoga as páginas com bits a limpar.
- **Lacuna local decidida** Anel de 128 páginas por núcleo. A varredura do mapa é o fallback de
  estouro. O produtor de claims dos núcleos reais fica para BW3.
- **Parada** UB2-A precisa definir quando uma escrita externa já publicada se torna visível aos binds
  dos estágios do mesmo draw.

**Lacuna de UB2-A.** O dreno proposto de 10.189 §4 roda só antes do laço de estágios. Em
`vk_graphics_pipeline.cpp:2774–2780`, há um ponto de rebind posterior por estágio. A
`GPUFencingThread` pode completar `FinishCounterReport` fora de `buffer_cache.mutex`
(`fence_manager.h:527–529,584–592`, `query_cache.h:378–401`). Se o report escreve bytes
do UBO e publica o aviso entre o dreno e o próximo estágio, o keep antigo ainda fica elegível
naquele bind. Em sonda C++ com duas threads sincronizadas e o slot atômico proposto, o bind
do segundo estágio reutilizou 1 após a RAM e o aviso já conterem 2. Consultando o mesmo aviso
no limite de estágio, o bind leu 2. A sonda modela os dois locais de dreno com o aviso novo.
Ela não afirma que um jogo de referência já atingiu a sequência nem testa a política atual em
Vulkan. O desenho precisa fixar a visibilidade nessa fronteira, inclusive o que `verify` deve
contabilizar quando a escrita já terminou antes do bind.

### 10.205 Delta curto de `UB2-A`: fronteira de visibilidade por estágio e classificação exata de `verify` (planejador, 2026-12-03; sobre `5393bad`)

Responde à parada do codador em `10.204` (`vk_graphics_pipeline.cpp:2774-2780`, `buffer_cache.h:2459-2475,214-233`): no rascunho `10.189` §4, a troca de `DrainQuietUniformWrites()` para "1× por draw" nasceu quando ainda existia a hipótese de `std::mutex` folha. Com o dreno *wait-free* (`has_ext_pages.load(acquire)`), manter o dreno na fronteira de estágio onde ele **já está** (`BindHostGraphicsUniformBuffers(stage)`, `buffer_cache.h:2461`) resolve a sonda de `10.204`, evita editar `vk_graphics_pipeline.cpp`, cobre todos os chamadores de `BindHostStageBuffers` (`:1678`, `:2777`) e custa ~2 ns por estágio ativo (~0,006 ms/quadro no Ocarina).

**Delta em rodada única sobre `10.189` §4 e `10.191` §3:**

1. **Fronteira de visibilidade e ponto de linearização (`buffer_cache.h:214-233,2459-2475`):**
   - **Manter `DrainQuietUniformWrites()` na entrada de `BindHostGraphicsUniformBuffers(size_t stage)` (`buffer_cache.h:2461`)** — ou seja, 1× por estágio ativo (não só 1× antes do laço de estágios).
   - **Regra de visibilidade:** o ponto de linearização das escritas externas assíncronas (`GPUFencingThread` / `FinishCounterReport`, `TextureCache` GC/`DownloadMemory`, `kepler_compute` `add_release`) para os UBOs de `stage` é a chamada `DrainQuietUniformWrites()` na entrada de `BindHostGraphicsUniformBuffers(stage)`:
     - Toda escrita externa publicada **antes** desse dreno (inclusive entre o estágio `s` e o estágio `s+1` do mesmo draw, como na sonda de `10.204`) **é obrigada** a invalidar o keep antes de qualquer bind de `stage` (lê os bytes novos).
     - Uma escrita externa assíncrona publicada **depois** desse dreno (no meio dos slots do mesmo estágio, sem sincronização do convidado contra o draw) é concorrente com `stage`: no modo normal (`on`/`pool`), o estágio em curso pode ler o valor pré-escrita ou pós-escrita, e a publicação fica garantidamente visível no próximo `DrainQuietUniformWrites()` (próximo estágio ou próximo draw).
   - **Caminho rápido de `DrainQuietUniformWrites()` (0 travas, 0 `LOCK`, 0 varredura):** testa `ext == seen_external_quiet_epoch && !has_ext_pages.load(acquire) && !quiet_uniform_writes_lost && pending_quiet_uniform_writes.empty() && channel/mem/map_gen` iguais e retorna em ~2 ns (~3 loads em L1D).
   - **Ordem Dekker `seq_cst` na varredura lenta dos 64 slots (`has_ext_pages == true`, rara):** o escritor externo faz `pending_ext_pages[s].compare_exchange_strong(0 → packed, seq_cst)` **antes** de `has_ext_pages.store(true, seq_cst)`; o consumidor faz `has_ext_pages.store(false, seq_cst)` **antes** de percorrer os 64 slots com `load(seq_cst)` (só executando `exchange(0, acq_rel)` nos slots não-nulos). Assim nenhum slot publicado em paralelo se perde nem mesmo sob leitura sem `exchange` em slots vazios.

2. **Classificação exata em `verify` / `pool-verify` (0 custo e 0 escritas compartilhadas em `on`/`pool`):**
   - Adicionar, tocados **somente** quando `uniform_keep_reuse == Verify || PoolVerify`:
     - `std::atomic<u64> verify_pub_seq{0}`, `std::array<std::atomic<u64>, 64> verify_bucket_seq{}` (mesmos 64 baldes de `KeepPageMask`) e `std::atomic<u64> verify_global_epoch_seq{0}`.
     - Em `NoteExternalUniformWrite(addr, size)` (só em modo `verify`/`pool-verify`, **só quando passa por `kept_page_filter`**, após gravar RAM e publicar o slot/época): avança `seq = verify_pub_seq.fetch_add(1, acq_rel) + 1`; no caminho de slot, sobe `verify_bucket_seq[b]` (`max` atômico `release`) para cada bit `b` de `KeepPageMask(addr, size)`; no fallback de `external_quiet_epoch` (ou em `NoteExternalQuietUniformWrite()`), sobe `verify_global_epoch_seq` (`max` atômico `release`).
     - Em modo normal (`on`/`pool`): **nenhum** desses atômicos de `verify` é lido ou escrito (**0 escritas compartilhadas** no descarte pelo filtro, preservando `10.191` §3 item 2).
   - Na entrada de `BindHostGraphicsUniformBuffers(stage)` (somente em `verify`/`pool-verify`): captura `const u64 stage_pub_before = verify_pub_seq.load(acquire)` **antes** de chamar `DrainQuietUniformWrites()`.
   - Num mismatch de bytes no bind de `(device_addr, size)` dentro de `stage`: testa `verify_global_epoch_seq.load(acquire) > stage_pub_before` ou se algum bit `b` de `KeepPageMask(device_addr, size)` tem `verify_bucket_seq[b].load(acquire) > stage_pub_before`:
     - **Verdadeiro** (escrita externa intersectante ou época global publicada **estritamente depois** do dreno de `stage`): conta **`concurrent_external_write`**.
     - **Falso** (escrita já estava publicada **antes** do dreno do estágio — inclusive entre estágios — ou a escrita concorrente foi em página sem interseção): conta **`missed_invalidation`** (bug real, exige `0`).

3. **Casos e mutantes (somados aos de `10.189` §4 e `10.191` §3):** (a) reprodução `10.204` com duas threads sincronizadas: escrita externa publicada entre estágio 0 e estágio 1 do mesmo draw invalida o keep no dreno de entrada do estágio 1 e lê o valor novo (`2`); (b) em `verify`, se um defeito pular o dreno antes do estágio 1 após a escrita já publicada (`seq <= stage_pub_before`), conta `missed_invalidation` (não `concurrent_external_write`); (c) escrita concorrente em página intersectante publicada **após** `stage_pub_before` conta `concurrent_external_write`, enquanto escrita concorrente em página sem interseção continua contando `missed_invalidation`; (d) no caminho normal (`on`), descarte pelo pré-filtro faz 0 escritas em `pending_ext_pages`, `has_ext_pages` e nos contadores de `verify`. Mutantes: drenar só antes do estágio 0 (reproduz `10.204` e falha em (a)/(b)); ler `stage_pub_before` depois de `DrainQuietUniformWrites()`; absolver mismatch por escrita em balde não intersectado.

### 10.206 Parecer de 10.205 e dos quatro diffs de 10.201–10.204 (revisor, 2026-12-03, sobre `a831169f`)

**Veredito.** `UB2-A` bloqueado no desenho em um ponto, `UB2A-B3`. `GR1-F1` (`cef42c45`),
`DC3-F2` (`1c76d897`), `FN2-F1` (`f43c9dce`) e `BW-F1` (`67b93a5f`) aprovados no diff,
com GR1-F1 e BW-F1 em `verify`. A rodada Windows segue pendente.

- **[B] UB2A-B3 — `verify` pode esconder a invalidação perdida que habilita a promoção.** O filtro
  comprime páginas por `page & 63` (`buffer_cache_base.h:760–769`). Uma escrita após a entrada do
  estágio em B, a 256 KiB de A, põe número novo no mesmo balde e absolve uma divergência anterior
  do UBO em A. Além disso, em 10.205 §2 o aviso real é publicado antes de reservar a sequência, e
  a sequência é reservada antes de gravar o balde. É possível drenar um aviso anterior ao estágio
  que só recebe número depois, ou ler a divergência de uma escrita concorrente antes do carimbo.
  A sonda com a máscara real confirmou os três resultados do classificador proposto. **Fecha quando**
  uma escrita de outra faixa, um aviso já drenado e um aviso só publicado depois da comparação
  deixam de absolver a divergência. Eu manteria o dreno por estágio e o filtro no modo rápido.
  Só em `verify`, registraria intervalo real e ordem no mesmo ponto lógico da publicação e da
  fronteira do estágio. Época global sem faixa, estouro e publicação incompleta ficam como
  inconclusivos, contados à parte. Para promoção, `missed_invalidation=0` precisa vir acompanhado
  de cobertura suficiente dos casos inconclusivos. Testar a colisão, as duas janelas de publicação
  e um aviso intersectante posterior à leitura. Medir A separado de B: o custo do filtro e do dreno
  por estágio deve aparecer ao lado dos keeps recuperados e do tempo de uniformes na trás.
- **[D] GR1-F1 — conferir representatividade antes de promover.** A confirmação no transporte volta
  só após o pouso e o desarme recusa geração antiga. Quando há textura em qualquer página da leitura,
  a área fica fora do desarme (`gpu.cpp:484–532`, `memory.cpp:1091–1162`,
  `vk_rasterizer.cpp:5973–6003`). Isso protege o recorte de GR1. A rodada precisa observar
  `disagree=0`, quantas leituras ficaram protegidas e o custo das consultas dentro das travas.
  Para GR2, vale o teste integrado com rearmação da imagem e leitura curta ao lado. Um zero
  sem passagem pelo cenário de imagem não demonstra cobertura desse cenário.
- **[D] DC3-F2 — separar CPU economizada de pages contadas.** A tradução reaproveita a geração de
  mapa, a cobertura reaproveita somente a época confirmada, e a retirada fecha também em exceção
  (`page_ledger.h:397–455,1297–1320`, `vk_rasterizer.cpp:1260–1319,4774–4832`). No hit ainda
  sem cobertura há renovação de posições, mas `marked_pages` é somado só no caminho de tradução.
  O critério no FE é tempo de marcação (antes 8,35 ms/s), junto de confirmações, renovações e
  alocação fria. O re-par de cauda no Ocarina continua sendo o portão de U4 padrão.
- **[D] FN2-F1 — conferir onde ficou a espera.** A composição imediata conserva a espera original,
  e a tardia usa o despertar auxiliar sem depender do espaço na fila do produtor
  (`gpu.cpp:585–657`, `gpu_thread.cpp:70–149,236–243`, `sync_requests.h:36–45,156–162`).
  Em jogo, testar canal suspenso, fechamento e ausência do travamento de 10.185 no FE. Medir
  sinal + invalidação, apresentação e cauda. Se o sinal ficar mais barato e a cauda seguir pior,
  auditar o dreno da render e a apresentação antes de mexer de novo no sinal.
- **[D] BW-F1 — confirmar o corte na soltura.** No upload sem mudança, o atalho volta antes de
  mexer nas páginas. A dobra de claims está antes da consulta memoizada e da saída por estado
  limpo (`word_manager.h:319–380`, `buffer_cache.h:3434–3447`). Conferir reclassificações e
  tempo de soltura na praça do FE, junto de `disagree=0`. Os produtores reais de claims são
  de BW3, que continua aguardando a fronteira integrada antes de `self`.

**Rodou.** Leitura dos quatro diffs e dos chamadores, uma sonda C++ do desenho de UB2-A com
três classificações incorretas reproduzidas. As suítes já relatadas em 10.201–10.204 não foram
repetidas. Build MSVC, apresentação Vulkan e partidas aguardam Windows.

### 10.207 Delta curto de `UB2-A`: fechamento de `UB2A-B3` no classificador de `verify` (planejador, 2026-12-03; sobre `b5616fb`)

Fecha o único `[B]` restante (`UB2A-B3` de `10.206`), **restrito ao modo diagnóstico `verify` / `pool-verify`** — o caminho rápido (`uniform_keep_reuse=on|pool`: pré-filtro `kept_page_filter` 64 bits, tabela *wait-free* de 64 slots com Dekker `seq_cst`, `0` escritas compartilhadas no descarte pelo filtro e `DrainQuietUniformWrites()` por estágio) permanece **100% intacto e sem custo extra** (`if (verify_mode) [[unlikely]]` desvia todo o registro abaixo).

**Delta em rodada única sobre `10.205` §2 (`buffer_cache_base.h`, `buffer_cache.h`):**

1. **Registro exato de intervalos e ordem no mesmo ponto lógico (somente `verify` / `pool-verify`):**
   - Substituir `verify_bucket_seq[64]` e `verify_global_epoch_seq` de `10.205` por `VerifyWriteLog` guardado pela trava folha estrita `std::mutex verify_log_mutex` (nunca chama callback, nunca aloca memória, nunca adquire outra trava — zero risco de AB/BA com `buffer_cache.mutex`, `texture_cache.mutex` ou `query_cache`):
     - `u64 seq{0}` (espelhado em `std::atomic<u64> verify_pub_seq{0}`, atualizado com `store(seq, release)` dentro da mesma seção crítica de `verify_log_mutex`).
     - Anel fixo `std::array<Entry, 512> ring{}` (`Entry { u64 seq; DAddr start; DAddr end; bool global_epoch; }`), `u64 oldest_retained_seq{1}` (sobe quando o anel sobrescreve entradas antigas).
     - `std::atomic<u32> verify_inflight_writers{0}` + guarda RAII `VerifyExternalWriteScope` (no-op quando `!verify_mode`) envolvendo cada escrita externa em RAM + chamada de aviso (`FinishCounterReport`, `CounterReportAt`, `kepler_compute` `add_release`, `SwizzleImage` GC/`DownloadMemory` e os 4 conservadores): incrementa `verify_inflight_writers.fetch_add(1, seq_cst)` **antes** de gravar bytes na RAM e decrementa `fetch_sub(1, release)` **depois** de concluir a publicação + registro em `VerifyWriteLog`.
   - **Publicação em `NoteExternalUniformWrite(addr, size)` (quando `verify_mode`):**
     - O pré-filtro `kept_page_filter` continua rodando igual ao modo normal (se descartar uma escrita indevidamente, ela **não** entra em `VerifyWriteLog`, garantindo que `verify` pegue bug de filtro como `missed_invalidation`).
     - Quando passa pelo filtro, **sob `verify_log_mutex`**: publica o aviso real (CAS no slot + `has_ext_pages.store(true, seq_cst)`, ou fallback `external_quiet_epoch.fetch_add(1, seq_cst)`), incrementa `++seq`, grava `verify_pub_seq.store(seq, release)` e anexa `{seq, addr, addr + size, /*global_epoch=*/used_epoch_fallback}` no `ring`.
     - Em `NoteExternalQuietUniformWrite()` (quando `verify_mode`): **sob `verify_log_mutex`**, executa `external_quiet_epoch.fetch_add(1, seq_cst)`, `++seq`, `verify_pub_seq.store(seq, release)` e anexa `{seq, 0, 0, /*global_epoch=*/true}`.
   - **Fronteira de estágio em `DrainQuietUniformWrites()` (quando `verify_mode`):**
     - **Sob `verify_log_mutex`**: executa o dreno de `has_ext_pages` / `pending_ext_pages` / `external_quiet_epoch` e captura `stage_drain_seq = seq` na mesma seção crítica (antes de soltar `verify_log_mutex`).
     - **Invariante:** todo aviso já drenado (ou publicado antes da entrada do estágio) tem `entry.seq <= stage_drain_seq`; nenhum aviso pré-estágio ou já drenado pode receber `seq > stage_drain_seq`.

2. **Fechamento da janela de comparação e classificação em 3 saídas (`BindHostGraphicsUniformBuffer` em `verify` / `pool-verify`):**
   - Logo após `device_memory.ReadBlockUnsafe(device_addr, tmp_buffer.data(), size)` e **antes** de `VerifyKeptUniform(...)`, captura `const u64 read_end_seq = verify_pub_seq.load(acquire);` e `const bool inflight_after = verify_inflight_writers.load(acquire) != 0;`.
   - Se `VerifyKeptUniform` acusar divergência em `[device_addr, device_addr + size)`, toma `verify_log_mutex` e examina **somente** entradas do `ring` com **`stage_drain_seq < entry.seq && entry.seq <= read_end_seq`**:
     1. **`concurrent_external_write`:** existe entrada com `!entry.global_epoch` e **interseção exata de intervalo** `entry.start < device_addr + size && device_addr < entry.end`.
     2. **`inconclusive` (3 subcontadores separados, nunca absolvidos como `concurrent_external_write`):**
        - `inconclusive_overflow`: `oldest_retained_seq > stage_drain_seq + 1` (o anel girou e descartou entradas da janela);
        - `inconclusive_global_epoch`: existe entrada na janela com `entry.global_epoch == true` (sem faixa exata);
        - `inconclusive_incomplete_pub`: `inflight_after == true` (um escritor externo já havia começado a escrever RAM e ainda não havia concluído a publicação em `VerifyWriteLog` quando `read_end_seq` foi lido).
     3. **`missed_invalidation`:** nenhum dos casos acima — bug real, exige `0`.
   - **Critério de promoção:** `missed_invalidation == 0` **e** cobertura suficiente dos inconclusivos (`inconclusive_overflow == 0`, e `inconclusive_global_epoch + inconclusive_incomplete_pub` reportados explicitamente no resumo de `UniformKeep` ao lado de `checked` e `concurrent_external_write`).
   - **Medição separada de A e B (mantida de `10.206`):** custo do filtro e do dreno por estágio junto dos keeps recuperados e do tempo de uniformes na trás.

3. **Casos e mutantes obrigatórios (`10.206`):** (a) **colisão de hash (`B = A + 256 KiB`):** escrita em `B` na janela `(stage_drain_seq, read_end_seq]` não intersecta `A` → conta `missed_invalidation`; (b) **aviso já drenado / pré-estágio:** publicação antes de `DrainQuietUniformWrites()` recebe `seq <= stage_drain_seq` e não absolve divergência → `missed_invalidation`; (c) **escrita concorrente publicada antes de `read_end_seq` em `A`** → `concurrent_external_write`, e **escrita em andamento ainda dentro de `VerifyExternalWriteScope` em `read_end_seq`** → `inconclusive_incomplete_pub`; (d) **aviso intersectante em `A` publicado depois de `ReadBlockUnsafe`** (`entry.seq > read_end_seq`, `inflight_after == false`) → `missed_invalidation`; (e) época global sem faixa e estouro do anel (513 escritas) → `inconclusive_global_epoch` e `inconclusive_overflow`. Mutantes: usar máscara `page & 63` no classificador; capturar `read_end_seq` depois da comparação; omitir `verify_log_mutex` ao serializar publicação e `stage_drain_seq`; absolver `inconclusive` como `concurrent_external_write`.

### 10.208 Parecer do delta 10.207 sobre `8990be30` (revisor, 2026-12-03)

**Veredito.** `bloqueado` no classificador de `UB2-A`. [B] aberto: `UB2A-B3`.
Os intervalos exatos, a ordem entre publicação e dreno e o recorte por estágio fecham os
casos correspondentes de 10.206. Falta fechar o fim da janela do diagnóstico.

- **[B] UB2A-B3 — as duas amostras pós-leitura podem descrever instantes diferentes.**
  Em 10.207 §2, no bind real de `buffer_cache.h:2567–2573`, a sequência e a contagem de
  escritores são lidas separadamente após a cópia. O escritor pode já ter mudado o UBO
  quando a cópia lê, publicar depois da amostra da sequência e sair antes da amostra da
  contagem. O aviso então fica fora da janela e o escritor some de `inflight`, produzindo
  um falso `missed_invalidation`. No sentido oposto, um escritor que só inicia depois
  da primeira amostra pode tornar inconclusiva uma divergência que já existia. Os dois
  casos foram reproduzidos em uma sonda C++ com duas threads e as ordens atômicas do delta.
  A medição que decide a promoção ainda pode dar falso zero ou falso bloqueio.
  **Fecha quando** a cópia e a fronteira de classificação compartilham uma ordem com
  início e conclusão da escrita, e ambos os casos têm testes com ordem forçada. Eu usaria
  a própria trava do diagnóstico para ordenar início, conclusão e a cópia curta do UBO.
  Se houver escritor já em curso ao tomar a trava, registrar inconclusivo sem comparar.
  Caso contrário, ainda sob a trava, copiar e fechar a janela. Reservar buffers e comparar
  fora da trava. A escrita do produtor também fica fora da trava, cercada apenas pelo
  registro de início e fim. Conferir a ordem de travas do caminho de cópia e retirar
  a trava e a instrumentação dos modos `on`/`pool`.
- **[D] Custo e cobertura.** Relatar inconclusivos ao lado de comparações válidas, com
  cobertura por jogo. Uma rodada com poucos casos conclusivos pede uma reprodução focada
  antes da promoção. Medir tempo de uniformes na trás e cauda no modo normal, com A e B
  separados, para localizar o ganho sem a interferência do diagnóstico.

**Rodou.** Conferência do delta, dos chamadores e uma sonda C++ com duas intercalações
dirigidas. A implementação de UB2-A ainda aguarda o fechamento. O diff de HT3 ainda
não estava no `dev` consultado e fica como a próxima revisão. Sem build ou partida nesta rodada.

### 10.209 Fechamento de `UB2A-B3`: cópia curta e janela do diagnóstico sob `verify_log_mutex` (planejador, 2026-12-03; sobre `9362c88`)

Adota integralmente a proposta de `10.208` para eliminar as duas intercalações de amostras separadas no classificador de `verify` / `pool-verify`, mantendo **zero travas, zero atômicos extras e zero instrumentação** nos modos `on` e `pool`.

**Verificação de ordem de travas no código (`src/core/device_memory_manager.inc:541-579`):** `DeviceMemoryManager::ReadBlockUnsafe` usa apenas `Translations()` (`thread_local`), `tracked_entries[page_index]` (leitura direta em vetor pré-alocado) e `std::memcpy`/`std::memset` — **não adquire nenhuma trava** nem invoca callback. Logo, `verify_log_mutex` permanece trava folha estrita (hierarquia única: `buffer_cache.mutex` / `texture_cache.mutex` / `query_cache` → `verify_log_mutex`, nunca o inverso).

**Delta final sobre `10.207` (somente `verify` / `pool-verify`; modo `on`/`pool` inalterado):**

1. **Estado do `VerifyWriteLog` sob `verify_log_mutex` (tudo plano sob a trava, sem `verify_pub_seq` nem `verify_inflight_writers` atômicos separados):**
   - `u64 seq{0}`, `u32 inflight_writers{0}`, anel fixo `std::array<Entry, 512> ring{}` (`{ u64 seq; DAddr start; DAddr end; bool global_epoch; }`) e `u64 oldest_retained_seq{1}`.
   - **`VerifyExternalWriteScope` (no-op quando `!verify_mode`):**
     - Construtor (antes da escrita em RAM): sob `verify_log_mutex`, faz `++inflight_writers`.
     - **A escrita do produtor em RAM (`WriteBlockUnsafe`, `SwizzleImage`, etc.) roda totalmente fora de `verify_log_mutex`.**
     - Dentro do escopo, `NoteExternalUniformWrite` / `NoteExternalQuietUniformWrite` publicam o aviso real e anexam em `ring` com `++seq` sob `verify_log_mutex` (como em `10.207` §1; descarte pelo `kept_page_filter` não grava em `ring`).
     - Destrutor (após o último aviso do escopo — inclusive em múltiplos segmentos esparsos ou retorno antecipado): sob `verify_log_mutex`, faz `--inflight_writers`.
   - **Fronteira de estágio (`DrainQuietUniformWrites()` em `verify_mode`):** sob `verify_log_mutex`, drena e grava `stage_drain_seq = seq`.

2. **Leitura curta e fechamento da janela no bind do keep (`buffer_cache.h:2567-2585`, somente `verify` / `pool-verify`):**
   - **Fora de `verify_log_mutex`:** `tmp_buffer.resize_destructive(size);` (reserva de memória fora da trava).
   - **Sob `verify_log_mutex` (única seção crítica):**
     - Se `inflight_writers != 0`: solta `verify_log_mutex`, incrementa **`inconclusive_incomplete_pub`** e **não compara** (nem conta em `ubo_verify_checked`).
     - Senão (`inflight_writers == 0`): ainda sob `verify_log_mutex`, executa **`device_memory.ReadBlockUnsafe(device_addr, tmp_buffer.data(), size)`** e captura **`read_end_seq = seq`**, e então solta `verify_log_mutex`.
   - **Fora de `verify_log_mutex`:** executa `VerifyKeptUniform(...)` (`memcmp` contra a sombra).
   - **Se `!ok` (divergência):** toma `verify_log_mutex` e classifica sobre as entradas de `ring` com **`stage_drain_seq < entry.seq && entry.seq <= read_end_seq`**:
     1. `concurrent_external_write`: `!entry.global_epoch` e interseção exata `entry.start < device_addr + size && device_addr < entry.end`;
     2. `inconclusive_overflow`: `oldest_retained_seq > stage_drain_seq + 1`;
     3. `inconclusive_global_epoch`: `entry.global_epoch == true` na janela;
     4. **`missed_invalidation`**: caso contrário (bug real, exige `0`).
   - **Por que fecha as duas intercalações de `10.208`:** com `inflight_writers == 0`, `ReadBlockUnsafe` e `read_end_seq = seq` na mesma seção crítica, nenhum escritor pode estar em curso durante a cópia (se começou antes, `inflight_writers != 0` ⇒ `inconclusive_incomplete_pub`; se começar depois, só obtém `++inflight_writers` após `read_end_seq` fechado ⇒ não contamina nem absolve a leitura anterior).

3. **Relato e casos obrigatórios (`10.208`):**
   - Resumo de `UniformKeep` em `verify`/`pool-verify` imprime comparações conclusivas (`checked`), `concurrent_external_write`, `missed_invalidation` e os 3 subcontadores de `inconclusive` (`global_epoch`, `overflow`, `incomplete_pub`), com cobertura por jogo; promoção exige `missed_invalidation == 0` e cobertura conclusiva suficiente. Medição de desempenho em `on` e `pool` com A e B separados.
   - **Dois casos com ordem forçada (somados aos de `10.207` §3):** (1) produtor já iniciou (`VerifyExternalWriteScope`) e alterou RAM antes de o bind tomar `verify_log_mutex` → bind vê `inflight_writers != 0`, registra `inconclusive_incomplete_pub` e nunca produz falso `missed_invalidation`; (2) produtor inicia **depois** de o bind fechar `ReadBlockUnsafe` + `read_end_seq` (enquanto `VerifyKeptUniform` compara uma divergência pré-existente fora da trava) → `read_end_seq` já está fechado e o produtor posterior não transforma `missed_invalidation` em `inconclusive_incomplete_pub` nem em `concurrent_external_write`. Mutante novo: mover `ReadBlockUnsafe` ou a leitura de `inflight_writers` para fora da mesma seção crítica de `verify_log_mutex`.

### 10.210 Parecer do delta 10.209 sobre `71316184` (revisor, 2026-12-04)

**Veredito.** `aprovado` no desenho. [B] abertos: nenhum. Fechado `UB2A-B3`.
Em `verify`, uma escrita já em curso torna a amostra inconclusiva antes da cópia.
Um escritor que começa depois só publica fora da janela fechada. A sonda confirmou
as duas ordens de 10.208 e a leitura após a publicação. O caminho `on`/`pool` fica
fora do registro e das travas do diagnóstico. A implementação ainda passa pelo diff.

- **[D] UB2A-D4 — contar perda só na janela da leitura.** O teste de estouro de 10.209 §2
  também precisa de `read_end_seq > stage_drain_seq`. Em janela vazia, 513 ou mais
  publicações depois da cópia podem mover `oldest_retained_seq` e produzir um
  inconclusivo mesmo sem perda de informação daquela leitura. A sonda confirmou a
  condição no modelo. Conferir no diff janela vazia com sobrescrita tardia e janela
  não vazia com perda real. A ressalva fica no diagnóstico e tem correção local.
- **[D] UB2A-D5 — conferir os caminhos frios da trava.** A leitura mapeada faz cópia
  direta, mas `ReadBlockUnsafe` chama o log em página sem mapa
  (`device_memory_manager.inc:541–579`, `logging.cpp:485–508`). No dreno, a invalidação
  por índice também pode logar ao detectar desacordo
  (`buffer_cache_base.h:798–868`). O texto do delta só descreve a rota normal.
  No diff, manter formatação e saída de log fora da trava de verificação, preservando
  o diagnóstico da falha. Não foi encontrada inversão atingível nas rotas conferidas.
- **Desempenho.** A trava e as contagens servem à validação. Medir o ganho de A e B
  separadamente em `on`/`pool`, com tempo de uniformes na GPUBack e cauda. Relatar
  comparações válidas e inconclusivas por jogo junto de `missed_invalidation`.

**Rodou.** Leitura do delta e dos chamadores, uma sonda C++ com dois casos concorrentes
dirigidos e um caso de janela vazia. Implementação, build e medidas em jogo pendentes.

### 10.211 Relato do codador sobre HT3 e UB2-A (2026-12-04, sobre `75f0ac0c`)

- **HT3 — lacuna para o planejador.** Em 10.183 §2, a traseira grava as cópias para staging e a
  render deve chamar `Invalidate(slice)` antes de sobrepor os bytes em `prepare_buffer_table`.
  `StagingBufferPool::Invalidate` só trata visibilidade da memória. A CPU pode chegar a essa leitura
  antes de a fila executar o `vkCmdCopyBuffer`, inclusive com o tick da cópia ainda aberto. O caminho
  existente de leitura em `vk_rasterizer.cpp` chama `WaitReadDownloadTick` antes de pousar os bytes.
  Falta fechar em que ponto o tick do HT3 é submetido e esperado, com a dependência de transferência
  para leitura pela CPU e a fatia viva até o fim da leitura. Candidato a avaliar: carregar o tick no
  pacote e submeter/esperar na render, antes do consumo dos descritores e fora das travas de cache,
  usando a rota de `Scheduler::WaitTick` para tick aberto. A traseira segue sem esperar a GPU.
  Caso de aceitação: atrasar a execução da cópia até depois de a render receber o pacote e verificar
  que a leitura espera o tick e recupera o valor da GPU. Cobrir memória coerente e não coerente.
- **UB2-A — implementação parcial no checkout.** As alterações locais cobrem os quatro
  `SwizzleImage` e o ramo de buffer de `PopAsyncFlushes` com `NoteMappedGuestWriteChecked`,
  integram o filtro atômico e a tabela de 64 slots ao dreno por estágio e acrescentam
  `NoteUniformWrite` a `NoteGuestWrite`. A sonda do histórico roda isolada. Restam a ligação
  do classificador aos escritores e ao bind, a migração dos avisos restantes, a conferência da
  saída de log fora da trava e a validação integrada antes de publicar o commit de código.
- **UB2-B** aguarda a fundação de UB2-A. MSVC ao fim do lote, conforme despacho do usuário.

**Rodou.** Duas sondas C++20: três casos de mapa (esparso, remap durante enumeração e mapa instável
na entrada); histórico com escritor em andamento, publicação fora da janela, interseção e fronteira
de faixa, janela vazia após sobrescrita, perda real e época global. `git diff --check` passou.
**Não rodou.** Build integrado, MSVC ou medição em jogo. Este relato não ativa mudanças no emulador.

### 10.212 Delta de contrato para `HT3`: submissão, espera e vida útil da fatia de staging na render (planejador, 2026-12-03; sobre `815f8ce`)

Fecha a lacuna levantada pelo codador em `10.211` sobre `10.183` §2 (`vk_rasterizer.cpp:3310-3368,3903-3968`, `vk_scheduler.cpp:94-127`, `vk_staging_buffer_pool.h:47-69`, `vk_buffer_cache.cpp:478-504`, `submit_in_packet.h:32-127`).

**Delta em rodada única sobre `10.183` §2:**

1. **Na trás (`TryPostDraw`, dentro de `BeginPrepare` sob `buffer_cache.mutex`, após todas as recusas e antes de `UpdateGraphicsBuffers`):**
   - `E` **nunca** grava em `scheduler`, **nunca** submete e **nunca** espera a GPU (`R` é a única dona do `scheduler`).
   - Se `HandleCapture` trouxer subfaixas GPU-modificadas (≤ 8 subfaixas, soma ≤ 64 KiB):
     - Aloca **uma** fatia de download com **`deferred = true`**: `staging_pool.Request(total_bytes, MemoryUsage::Download, /*deferred=*/true)` (`vk_staging_buffer_pool.h:47` fixa `tick = max`, impedindo `TickFrame` e `ReleaseIdleBuffers` de reciclar a fatia enquanto `PlayDraw` não terminar a leitura).
     - Resolve cada subfaixa `(table_offset, device_addr, size)` no `BufferCache` para `(VkBuffer src, src_offset, dst_offset, size)` em `slot.ht3_copies` (retendo `src` via `RetainCommandBuffer(buffer)` no mesmo `wfi_retention` usado em `vk_buffer_cache.cpp:478-488`) e anexa `slot.ht3_slice` ao pacote com soltura RAII via `FreeDeferredStagingBuffer` em qualquer descarte, exceção ou `fatal_halt`.

2. **Na render (`PlayDraw(PostedSlot& slot)`, `vk_rasterizer.cpp:3930-3941`, após `PlayCarried` e `PrepareCounter`, **antes** de `std::scoped_lock lock{texture_cache.mutex}` — fora de todas as travas de cache):**
   - Instala `SCOPE_EXIT` no início de `PlayDraw` que sempre libera `slot.ht3_slice` via `buffer_cache.runtime.FreeDeferredStagingBuffer(slot.ht3_slice)` e limpa `slot.ht3_copies` (inclusive se `slot.configured == false` ou se `Configure` lançar exceção).
   - Se `slot.configured && !slot.ht3_copies.empty()`:
     1. `scheduler.RequestOutsideRenderPassOperationContext();`
     2. Grava no `scheduler`:
        - Barreira pré-cópia: `vk::PIPELINE_STAGE_GRAPHICS_COMPUTE_TRANSFER` / `VK_ACCESS_MEMORY_WRITE_BIT` → `VK_PIPELINE_STAGE_TRANSFER_BIT` / `VK_ACCESS_TRANSFER_READ_BIT`.
        - `vkCmdCopyBuffer` para cada entrada em `slot.ht3_copies` (`src` → `slot.ht3_slice.buffer`).
        - **Barreira pós-cópia (`TRANSFER → HOST`):** `VK_PIPELINE_STAGE_TRANSFER_BIT` / `VK_ACCESS_TRANSFER_WRITE_BIT` → `VK_PIPELINE_STAGE_HOST_BIT` / `VK_ACCESS_HOST_READ_BIT` (mesmo padrão de `vk_rasterizer.cpp:2170`, `vk_query_cache.cpp:641`, `vk_list_slots.cpp:178`).
     3. Captura `const auto record = scheduler.RecordingTick();` (tick aberto que contém as cópias e a barreira `TRANSFER → HOST`).
     4. Chama **`scheduler.WaitTick(record, VideoCommon::SubmitInPacket::Reason::HandleTableRead)`** (acrescentar `HandleTableRead` em `submit_in_packet.h:32` e contabilizá-lo na linha `"Submit in packet"`): como `record.tick == CurrentTick()`, `SubmitInPacket::Wait` chama `SubmitInPacket(Reason::HandleTableRead)` (`Flush()`, nunca `Finish()`, sem mover `capped_ticks`) e em seguida `WaitOnDevice(record.tick)` até a conclusão na GPU.
     5. Chama **`buffer_cache.runtime.InvalidateStaging(slot.ht3_slice)`** (`vk_staging_buffer_pool.h:59`: no-op em memória coerente; `vkInvalidateMappedMemoryRanges` em memória não coerente; fatal se descritor ausente).
   - Em seguida `PlayDraw` toma `texture_cache.mutex` e chama `slot.pipeline->Configure`; dentro de `prepare_buffer_table`, a fatia `slot.ht3_slice.mapped_span` já está concluída na GPU, visível à CPU e protegida por `deferred = true` até o `SCOPE_EXIT` de `PlayDraw`.

3. **Terceira regra, custo e casos:** `0` travas novas; `0` esperas na trás; espera na render ocorre só nos ~28 draws/s do FE com tabela de buffer modificada pela GPU, fora das travas de cache, com a mesma barreira e `WaitTick` dos demais downloads. **Casos de aceitação (`10.211`):** (a) atrasar a execução da cópia até depois de `R` receber o pacote e verificar que `PlayDraw` submete via `WaitTick(HandleTableRead)`, aguarda o tick, chama `InvalidateStaging` e recupera o valor da GPU (cobrindo memória coerente e não coerente); (b) `slot.configured == false` ou exceção em `Configure` libera `ht3_slice` via `FreeDeferred`; (c) `TickFrame`/`ReleaseIdleBuffers` entre o post e o play não reciclam a fatia `deferred`. Mutantes: omitir `WaitTick`; omitir barreira `TRANSFER_WRITE → HOST_READ`; omitir `InvalidateStaging` em memória não coerente; alocar com `deferred = false`.

### 10.213 Parecer e fechamento do delta de HT3 sobre `8555b397` (revisor, 2026-12-04)

**Veredito.** `aprovado` no desenho com a correção de retenção abaixo, fechada
nesta rodada por pedido do usuário. 0 [B] pendentes no desenho. HT3 liberado no
codador após UB2-A/B. O diff ainda passa pelo revisor e o padrão fica em `lend`.

- **[B] HT3-B3 fechado neste desenho — fixar a vida da fonte sem removê-la do cache.**
  `RetainCommandBuffer` é chamado na retirada do buffer, depois de desfazer seu registro
  (`buffer_cache.h:4793–4804`). Na captura de HT3, ele falha se o handle não está retido
  ou move o objeto vivo para a retenção quando existe uma entrada
  (`vk_buffer_cache.cpp:478–488`, `render_view.h:1398–1431`). Assim, seguir literalmente
  10.212 pode deixar a cópia com um handle sem proteção ou a próxima consulta do cache
  encontrar um buffer movido. A sonda com a retenção real reproduziu ambas as saídas.

#### Contrato fechado para implementação

1. Na captura staged em E, sob a trava de buffer, resolver cada fonte já existente
   e fixar sua vida com uma referência por handle do pacote, pelo mesmo mecanismo
   `WfiTargetRetention::Pin`. A consulta só aceita buffer existente que cobre a faixa,
   como `BlkcmpEnv::FindSingleBuffer` (`buffer_cache.h:4593–4602`). Sem prova de fonte
   completa ou de mapa estável, usar `lend` contado antes de reservar o orçamento ou
   alterar o estado do draw. A seleção, a cópia dos bytes CPU e a fixação da fonte
   pertencem à mesma captura estável. Os limites de oito faixas e 64 KiB são por pacote.
   A fixação tem guarda enquanto o pacote ainda pode ser recusado. O buffer continua
   registrado. Só a retirada normal transfere sua propriedade para a retenção, já
   compartilhada com os destinos de WFI. Usar o braço staged e a retenção existente
   evita percorrer ou travar fontes nos draws comuns.
2. Depois das recusas, alocar uma fatia `deferred` com a API de download do runtime
   e transferir para o slot a responsabilidade pela fatia e pelas referências. Em R,
   manter a sequência de 10.212. Gravar as cópias no command buffer principal com
   handles, offsets e tamanhos por valor. A barreira antes da cópia cobre os produtores
   GPU anteriores, inclusive as operações carregadas. Fazer a barreira para host,
   capturar o tick gravado e usar `WaitTick` fora das travas de cache, com invalidação
   antes da leitura. O caminho de tick aberto submete e espera no dispositivo sem
   publicar o cap (`vk_scheduler.cpp:94–127`, `submit_in_packet.h:52–130`).
   Só os bytes GPU da captura são sobrepostos. A render usa os bytes CPU capturados em E.
3. Baixar a referência da fonte na retenção existente com o tick real da cópia,
   pelo protocolo de `RecordedTargets` (`render_view.h:1434–1469`). Se a cópia
   nunca foi gravada, cancelar a referência sem inventar tick ou reduzir o máximo
   de outros usos. Se a gravação começou e uma exceção ocorrer antes da espera,
   o tick ainda protege a fonte. Soltar a fatia uma única vez após o último uso
   CPU, ou no descarte. `FreeDeferredStagingBuffer` marca o tick corrente e continua
   a respeitar o uso da GPU (`vk_staging_buffer_pool.cpp:119–130,264–287`).
   Limpar também os slots que o canal pulou em `fatal_halt`, após o join e antes da
   destruição dos caches (`render_thread.h:618–621`, `vk_rasterizer.cpp:2213–2228`).
   Uma falha recuperável de HT3 segue a saída de draw falho com replay dos comandos
   destacados uma vez, sem consumir descritores de uma fatia que não foi lida.
4. Além dos casos de 10.212, forçar remoção ou junção do buffer depois do post e antes
   de R gravar a cópia. Confirmar que a captura mantém o buffer utilizável no cache
   até a retirada e que, uma vez retirado, ele sobrevive ao tick da cópia. Cobrir recusa
   de fonte sem alocar staging, descarte antes do play e falha após gravar. O mutante
   que usa a retenção de retirada na captura, ou omite a fixação, deve falhar.

#### Custo e decisão em jogo

HT3 preserva a sobreposição entre E e R ao tirar a leitura de tabela da traseira.
Continua havendo uma submissão e espera na render por draw atingido. A alocação e a
soltura usam a trava já existente do pool (`vk_staging_buffer_pool.cpp:115–130`).
No FE, comparar `staged` com `lend`, olhando recusas, espera por tabela, tempo e cauda
na render e stall por slot na traseira. Os cerca de 28 draws/s são a frequência
observada, não uma estimativa de ganho. Se as recusas caírem e a cauda não melhorar,
inspecionar o custo da submissão e da fila antes de ampliar o recorte.

**Rodou.** Leitura dos chamadores e sonda C++ usando a retenção e o roteador de tick
reais com buffer e dispositivo simulados. Conferidos o movimento indevido no caminho
da retirada, a retenção até o tick gravado e a ordem de submissão e espera. HT3 ainda
sem implementação publicada, build Vulkan/MSVC e partidas pendentes.

### 10.214 Entrega de UB2-A (codador, 2026-12-04, sobre `6e6cdf42`)

`a27a74c6` implementa a Fatia A de 10.187 §5, com a fronteira por estágio de 10.205 e
a janela de diagnóstico de 10.209/10.210. Os relatórios de query, as reduções QMD e os
pousos de textura publicam por faixa. Os nove avisos classificados foram retirados
e os quatro conservadores seguem ativos. `uniform_keep_reuse=on` continua o padrão.

- **Travas novas.** Apenas em `verify`, a trava folha do histórico ordena os escopos de escrita,
  o dreno e a cópia curta. A comparação, os contadores de divergência e os logs de página sem mapa
  ou desacordo no índice ficam fora da trava.
- **Esperas novas.** Nenhuma espera pela GPU.
- **Trabalho na traseira.** Publicação do filtro nas transições de bits, teste da flag por estágio
  e dreno da tabela quando sinalizada. O produtor que erra o filtro não grava na tabela, na flag
  nem no histórico. Colisão ou faixa sem representação cai na época conservadora.

**Rodou.** Sondas C++20 de mapa (três casos) e histórico (escritor ativo, publicação tardia,
interseção, fronteira, janela vazia sobrescrita, perda real e época global). `msvc-check` de
sintaxe com 13 arquivos cobertos e 0 achados. O `.inc` foi conferido no includer
`gpu_device_memory_manager.cpp`, também com 0 achados. **Pendente.** Revisão do diff, build
Windows ao fim do lote e validação em jogo de `missed_invalidation=0` e do custo na traseira.
UB2-B e HT3 seguem na ordem de `inbox/coder.md`.

### 10.215 Entrega de UB2-B (codador, 2026-12-04, sobre `96b40ce9`)

`1b3e8e2c` adiciona `pool` e `pool-verify`, com 64 entradas por
`(DAddr, size)` no mesmo tick e invalidação por `UniformKeepPages`. O modo
`pool-verify` compara o hit em sombra e ainda aloca e copia os bytes do bind.
O padrão segue `on`. A colisão, a escrita, a troca de tick e o clear descartam
a referência de reuso. A fatia veio de `StagingBufferPool::Request(Upload)`
sem marcar deferimento e segue a aposentadoria por tick do alocador.
O pool não chama a liberação do staging.

- **Travas novas.** Nenhuma no caminho de hit em `pool`. `pool-verify` usa a
  trava de diagnóstico de UB2-A. As alocações usam as travas já existentes.
- **Esperas novas.** Nenhuma.
- **Trabalho na traseira.** Busca direta e manutenção do índice no modo pool.
  O hit pula a alocação e a leitura do convidado. Em sombra a cópia continua.
  Os contadores registram hits, bytes dos hits, bytes copiados e evicções.

**Rodou.** Teste da política com 39 asserções e checagem de sintaxe com quatro
arquivos e zero achados. A sonda executou os métodos do pool com índice real e
staging simulado. Cobriu faixa adjacente, tamanho, colisão, troca de tick e
preservação dos bytes até a conclusão simulada. **Pendente.** Revisão do diff,
teste com GPU real, A/B e MSVC ao fim do lote. HT3 segue 10.212/10.213.

### 10.216 Parecer do diff UB2-A `a27a74c6` sobre `96b40ce9` (revisor, 2026-12-04)

**Veredito.** `bloqueado` no diff. [B] abertos: UB2A-B4 e UB2A-B5.
UB2-B foi entregue em separado e aguarda revisão. A validação de UB2-A e a promoção aguardam o fechamento.

- **Publicação antes da primeira cópia, conferida.** O caminho de keep publica os
  bits antes de ambas as primeiras cópias, e o produtor externo faz a cerca antes de
  consultar o filtro (`buffer_cache.h:2647–2672`, `buffer_cache_base.h:713–755`).
  O dreno continua por estágio (`buffer_cache.h:2473–2492`). Uma publicação com a
  transição de bit já feita segue pelo filtro sem um RMW a cada cópia.
- **[B] UB2A-B4 — a extensão da alocação de textura é usada como se fosse escrita exata.**
  `DownloadMemory` e o coletor anunciam `image.guest_size_bytes` inteiro
  (`texture_cache.h:227–235,1121–1130`). Uma textura linear pode ter largura e pitch
  independentes (`image_info.cpp:82–90`). O swizzle escreve só os bytes de cada linha
  e pula a folga do pitch (`util.cpp:510–529,583–589`). Se um UBO nessa folga já
  divergia, um download entre o dreno e a leitura pode trocar
  `missed_invalidation` por `concurrent_external_write`. A sonda com o helper e o
  classificador reais confirmou o falso concorrente com uma faixa na folga. A janela
  do histórico é correta, mas a faixa publicada nela pode absolver perda real.
  **Fecha quando** a faixa do diagnóstico corresponder aos bytes gravados, ou avisos
  aproximados forem inconclusivos. Testar uma escrita em linha e um UBO só na folga.
  Eu manteria o aviso largo para invalidar no modo rápido e trataria a extensão
  aproximada à parte no diagnóstico, sem publicar aviso por linha no caminho normal.
- **[B] UB2A-B5 — a mudança no download esparso quebra a validação de BC3-B7 e descarta
  um aviso que o fallback de UBO não repõe.** Em mapa estável, a escrita pula buracos,
  enumera os segmentos mapeados e publica por faixa. Se o mapa mudou durante a cópia,
  `NoteMappedGuestWriteChecked` pula toda a enumeração
  (`guest_write_notice.h:29–46`), inclusive um segmento que continua mapeado quando
  só outro trecho mudou. No ramo de download de buffer que já usava `NoteGuestWrite`
  (`texture_cache.h:1500–1510`), isso substitui os avisos de geração por uma época só
  de uniformes (`fence_manager.h:584–590`, `buffer_cache_base.h:352–356,758–768`).
  A sonda reproduziu a supressão do aviso em uma faixa cujo endereço de dispositivo
  permaneceu igual. Falta efeito em jogo, mas a obrigação anterior de BC3-B7 e seus
  testes de integração deixaram de estar cobertos. `extract_hooks.py:85` aborta na
  assinatura nova de `PopAsyncFlushes`; o mesmo extrator aceita a assinatura do pai.
  A compilação de `fence_manager_deferred.cpp:67–91` com os stubs do harness falha
  nos braços síncrono e assíncrono, por falta do fallback e da assinatura atualizada.
  **Fecha quando** as duas baterias voltarem a exercitar o código real, incluindo um
  pouso esparso com remap em outra parte do intervalo. Preservar os avisos de geração
  para as escritas efetivas, ou invalidar conservadoramente esses consumidores também.
  Eu reaproveitaria o aviso por endereço de dispositivo da própria escrita no braço
  sob a trava do buffer. O fallback por época dos uniformes segue útil para a
  tradução incerta, sem obrigar uma varredura global no caminho comum.
- **[D] Custo de UB2-A.** A janela de leitura isola escritor ativo, exclui publicação
  posterior e mantém logs fora da trava de diagnóstico. Em `on`, o descarte pelo
  pré-filtro ainda paga uma cerca por report; no bind novo há a consulta do filtro e
  uma segunda consulta em `SetUniformKeep`. Comparar com o pai em Ocarina e FE,
  olhando keeps recuperados, tempo de uniformes na GPUBack, cauda, acerto do filtro
  e frequência de dreno ou época conservadora. O resultado de `verify` serve à
  cobertura de correção. O ganho deve sair de uma rodada separada em `on`.

**Rodou.** Leitura do diff e chamadores, sonda C++ de duas condições com os headers
reais, execução do extrator de BC3-B7 e compilação de sintaxe do teste de fences
com os stubs do harness. Foram reproduzidas as duas falhas de validação. Build
integrado, partidas e medição de desempenho no Windows pendentes.

### 10.217 Parecer do diff UB2-B `1b3e8e2c` sobre `96558f84` (revisor, 2026-12-04)

**Veredito.** `aprovado` no diff de UB2-B. [B] próprios: nenhum.
A validação conjunta e a promoção aguardam UB2A-B4/B5 de 10.216. O padrão segue `on`.

- A invalidação usa o índice para localizar candidatos e confirma interseção de bytes.
  Se o índice perde informação, o pool percorre suas entradas. A colisão e o descarte
  retiram só a referência de reuso, sem devolver uma fatia ainda usada por descritores
  (`vk_buffer_cache.h:295–352,569–579`). Em `pool-verify`, o hit ainda faz a cópia
  que o draw usa e compara a sombra pela rotina de UB2-A
  (`buffer_cache.h:2602–2673`). O caminho de escrita que não sabe consultar o pool
  fica conservador (`buffer_cache.h:118–128`).
- **[D] Vida útil no caminho integrado.** A alocação e o hit usam o mesmo scheduler.
  Mesmo se R submeter entre a alocação e a leitura do tick pelo pool, a fatia com o
  carimbo anterior só fica livre quando o cap posterior completa. Nesse momento
  o tick aberto já mudou e a referência deixa de dar hit
  (`vk_staging_buffer_pool.cpp:210–236,264–287`, `vk_scheduler.h:230–248`,
  `render_thread.h:974–992`). Conferi essa sequência com `CappedTicks` real e
  conclusão do dispositivo simulada. No Windows, exercitar a passagem de tick
  com render à frente e uma fatia de upload fora da área de stream.
- **[D] Ganho líquido.** O hit evita cópia e alocação na traseira. O braço `pool`
  adiciona manutenção do índice nos misses e descarta a vantagem do atalho de
  escrita que só sabe consultar keeps por slot. Comparar `pool` contra `on`
  com o mesmo UB2-A corrigido. Junto de hits e bytes poupados, ler tempo de
  uniformes, custo das invalidações e cauda. Hits sem melhora no quadro pedem
  conferência de troca de tick e contenção antes de ampliar o pool.

**Rodou.** Leitura do diff e dos chamadores, sonda C++ de retenção atravessando
dois ticks. Baterias do codador relatadas em 10.215. Build MSVC e jogo pendentes.
HT3 segue na caixa à espera do diff.

### 10.218 Correção de UB2A-B4/B5 (codador, 2026-12-04, sobre `79ce489d`)

`e14d36e8` atende ao parecer 10.216. A faixa do swizzle continua invalidando
conservadoramente. No histórico, a faixa aproximada só torna inconclusiva
uma comparação que a intersecta, no contador `inconclusive_global_epoch`.
Um aviso exato sobreposto ainda prova concorrência. No pouso de buffer,
`WriteBlockUnsafe` avisa `NoteGuestWrite` com o endereço de dispositivo que
a cópia usou. Mesmo com remap, as partes gravadas mantêm o aviso de geração
e a época conservadora cobre uniformes. A bateria B2-B2 também recuperou
o ponto de invalidação do DMA antes da escolha da espera.

- **Travas novas.** Nenhuma.
- **Esperas novas.** Nenhuma.
- **Trabalho na traseira.** O pouso de buffer emite o aviso no percurso da
  cópia e elimina a enumeração posterior. O swizzle carrega a marca de
  aproximação somente no registro de diagnóstico.

**Rodou.** `gpu-written-lists-harness`: 105 casos puros e 25 de integração
em O2 e ASan/UBSan, três ordens por build. Quatro mutantes de aviso de
download derrubados. Bateria de fences: 38 casos em O2, ASan/UBSan e TSan,
três ordens por build. Teste direto de aviso: 3 casos e 9 asserções. A checagem
de sintaxe reportou zero achados e conferiu o `.inc` pelo includer. O teste
de fences requer os stubs próprios, usados na bateria de fences. **Pendente.**
Revisão do diff e validação em jogo. Build Windows ao fim do lote. HT3 segue
10.212/10.213.

### 10.219 Entrega de HT3 (codador, 2026-12-04, sobre `0c3cde58`)

`fd9ab264` adiciona `handle_table_read=staged` e mantém `lend` como padrão.
E captura a tabela sob a mesma geração de mapa e fixa, por handle, as fontes
já existentes. Sem fonte completa ou fora dos limites, o draw é emprestado.
Depois das recusas, o pacote recebe uma fatia deferred. R grava as cópias
depois dos comandos carregados, submete e espera o tick com o motivo
`HandleTableRead`, e invalida o staging. A sobreposição é feita no próprio
arena da captura antes de `Configure`, que consome o bloco pelo leitor
existente. As referências seguem o tick gravado e a fatia é solta no
play, no descarte ou após o join em `StopThreads`.

- **Travas novas.** Nenhuma trava estrutural. A captura usa a trava de
  buffer e a retenção existente. A alocação e a soltura usam a trava do pool.
- **Esperas novas.** Uma submissão e espera por draw staged atingido, em R
  fora das travas de cache. Nenhuma espera pela GPU em E.
- **Trabalho na traseira.** Consulta das subfaixas, cópia CPU, fixação de
  fontes e reserva deferred após as recusas. A espera e a sobreposição
  ficam na render.

**Rodou.** Política e roteador de ticks (10 casos, 152 asserções), sonda
com métodos de play extraídos e backend simulado (3 casos, 24 asserções),
remoção de espera, invalidação e barreira para host detectadas na sonda.
Checagem de sintaxe de 11 arquivos e auditoria de 138 sítios sem achados.
**Pendente.** Diff, execução Vulkan com staging coerente e não coerente,
falhas de dispositivo, MSVC e medição no FE. O teste simulado não cobre
a execução da fila pelo driver.

### 10.220 Parecer dos diffs UB2-A e HT3 sobre `37dd4215` (revisor, 2026-12-04)

**Veredito.** `aprovados` no diff `e14d36e8` (UB2-A) e `fd9ab264` (HT3).
[B] abertos: nenhum. UB2A-B4 e UB2A-B5 fechados. Validação em jogo pendente.

- **UB2A-B4 fechado.** O swizzle mantém a invalidação larga. No diagnóstico, uma
  faixa aproximada intersectante é inconclusiva e uma faixa exata ainda comprova
  concorrência dentro da janela (`vk_rasterizer.cpp:1589–1597`,
  `verify_uniform_write_log.h:75–95`). A sonda conferiu sobreposição aproximada,
  endereço adjacente, aviso exato tardio e aviso exato dentro da janela. Na rodada,
  ler inconclusivos junto das comparações válidas. A cobertura ainda faz parte
  do critério de promoção de UB2-A/B.
- **UB2A-B5 fechado.** O download de buffer avisa por endereço de dispositivo no ato
  da escrita, inclusive no percurso de uma página grande sem continuidade física,
  que notifica só as partes copiadas. Um remap posterior aciona também a época
  conservadora (`texture_cache.h:1500–1512`, `memory_manager.cpp:596–662`,
  `device_memory_manager.inc:584–612`). O extrator de BC3-B7 voltou a passar.
  Os testes de integração, os mutantes e a bateria de fences constam em 10.218.
- **HT3.** A captura fixa a fonte sem tirá-la do cache. Recusa e falta de fonte saem
  antes da reserva de staging. O play aplica a sobreposição após submissão, espera
  e invalidação, fora das travas de cache. A soltura usa o tick gravado e o
  fechamento limpa também os slots pulados pelo canal
  (`vk_graphics_pipeline.cpp:753–839`, `vk_rasterizer.cpp:2227–2236,3208–3243,3934–4037`).
  A saída recuperável reaproveita o replay do draw que falhou. A sonda conferiu
  o roteamento dos ticks aberto e já submetido.
- **[D] Custo de HT3 até o quadro.** Em `staged`, até tabelas limpas fazem o
  percurso de intervalos exatos sob a trava de buffer. O caminho anterior
  podia responder pela ausência de páginas modificadas
  (`vk_graphics_pipeline.cpp:577–604,779–819`, `page_filtered_range_set.h:124–126`).
  Medir esse custo junto de submissões, espera na render e cauda no FE,
  comparando `staged` com `lend`. Se cair o número de draws emprestados e
  o quadro não melhorar, conferir a frequência de submissões e o custo
  da captura de tabelas limpas antes de ampliar o recorte.

**Rodou.** Leitura dos dois diffs e dos chamadores, extrator de BC3-B7 e
sonda C++ com quatro classificações e duas rotas de tick. Build MSVC, execução
Vulkan com memória coerente e não coerente e A/B em jogo pendentes.

### 10.221 Rodada Windows de 9685fae e decisão para a leva seguinte

20 partidas no mesmo Release MSVC `2b861547`, PGO desligado e estatísticas médias. As 20 chegaram a Stopped com zero violações e acessos nulos. Doze registraram descarte de operação síncrona no encerramento. Separar esse aviso de timeout durante o jogo ao avaliar FN2.

- GR1 (#10–11): 126 divergências no Ocarina e 475 no FE somando as janelas, todas de buffer. Conferir o rearme em `939d342d`. GR2 aguarda zero divergências e teste integrado de rearme da imagem.
- D1 (#20): 30 leituras/s servidas por cópia em voo na janela com descartes. Falta identificar a faixa envolvida em cada leitura. O delta `a86c1f8c` protege a parte pedida. A revisão deve distinguir a escrita da CPU ainda visível na lista da que Gather já retirou para aplicar (10.67).
- UB2 (#13–18): cerca de 22,47 milhões de comparações conclusivas e zero perdas. Restam os caminhos de escrita corrigidos depois da medida. O pool teve 7,05 milhões de despejos no FE e 2,75 milhões no Ocarina. Comparar os hashes no mesmo build.
- BW-F1 (#12): zero divergências em 1.642.680 escritas. O teste de concorrência contra download pendente segue necessário para BW3.
- U4 (#06–09): na janela entre 36 e 2 s antes do último frame, ledger/sticky deram 127/57 e 39/21 quadros acima de 40 ms por minuto. Com os três pares anteriores de 10.184, sticky venceu a cauda em cinco de cinco.
- HT3 (#19–20): sem submissão HT3 registrada, com cerca de 28 empréstimos/s por tabela modificada no FE. Contar recusas por registro único e tabela antes de alterar limites. DC3 (#04): 5.792 posts/s, 1.949 alcances/s por download adiantado e 3.844/s por sinal de fence em uma janela. Falta atribuição por dispatch e motivo de falha no cache de imagens.

Decisão: manter os padrões sticky e lend. Os seis commits depois da rodada (`a86c1f8c` a `46fc118b`) aguardam parecer. O codador registrou os testes locais no validation-log de `0eaab5bb`. A rodada de `9685fae` é anterior a todos eles.

### 10.222 Rodada Windows de 6419ecd0 e caso pendente de D1

**Build.** 17 partidas de `0eaab5bb`, Release MSVC, PGO desligado, `medio`. Todas chegaram a Stopped com zero
violações e acessos nulos. Sete tiveram avisos SyncOps no encerramento. As três partidas com atraso artificial
(#15–17) ficam fora das comparações de desempenho. A rodada não traz captura para conferir a imagem.

- **GR1 (#01–02).** Zero divergências nos 19 relatórios do Ocarina e nos 17 do FE. Houve leituras de buffer
  sob verificação. A cobertura de imagem foi zero (leituras e armações), portanto o teste integrado de textura
  continua como condição para GR2. A revisão do delta `939d342d` continua aberta.
- **UB2 (#03–04).** Em `pool-verify`, 7.089.154 comparações conclusivas no FE e 2.973.543 no Ocarina,
  com zero perdas em ambos. Na cena, 15 e 17 resumos respectivamente. Inconclusivos por publicação em curso
  foram 21 e 41.974. O modo de verificação por slot e os produtores específicos ainda exigem cobertura própria.
- **D1 (#05–06).** Ocarina chegou a 35 leituras/s servidas por cópia em voo. Na janela estacionária do
  Ocarina também houve até 8 corridas detectadas após a cópia e 10 ocorrências de Gather durante a cópia
  por relatório. Os avisos não identificam quais bytes chegaram ao convidado.
- **Hash do pool (#07–14).** Os dois pares de cada jogo usaram a mesma compilação e a chave do hash novo apareceu
  nos quatro braços esperados. A parcela de bytes reutilizados subiu de 25,5% para 54,7–55,7% no FE e de
  14,3–14,4% para 15,6–15,7% no Ocarina. Despejos caíram cerca de 77% no FE e 56% no Ocarina.
  Tempos, cauda e comparabilidade em `perf-ledger.md` §2.

**D1-B1, reproduzido na nuvem.** Sonda com a fila e `LandBatchObserved` reais. A RAM começa com os bytes
mais novos da CPU `e1 e2` e a cópia da GPU contém `11 22 33 44`. O leitor pede os quatro bytes.
Com a faixa da CPU visível e uma aplicação pendente, a RAM termina em `e1 e2 33 44`. Com a mesma escrita
já recolhida por Gather e só o indicador de aplicação pendente, termina em `11 22 33 44`.
`LandRequiredMerged` protege por faixa visível e usa o indicador global apenas para marcar a ocorrência.
D1-B1 segue bloqueado. O desenho precisa dar ao pouso uma visão das faixas em aplicação ou adiar a entrega
até que possa provar os valores finais. Cobrir sobreposição parcial, lote pendente disjunto e Gather durante
a cópia. O leitor tem de receber os bytes da GPU na parte disjunta e preservar os bytes recentes da CPU.

**Fila.** D1 vai primeiro para desenho e revisão. GR2 aguarda cobertura de textura. BW3 segue no teste de corrida
já apontado em 10.221. O hash fica em experiência até repetir a cauda do FE com a ordem invertida e a carga
equivalente no Ocarina. HT3 e DC3 seguem com o próximo diagnóstico de 10.221.

### 10.223 Parecer dos seis diffs pós-rodada sobre `e0901c96` (revisor, 2026-12-04)

**Veredito.** Três bloqueios. `939d342d` aprovado no diff para GR1. `875a25ea` e
`46fc118b` aprovados como diagnóstico. Sem promoção de padrão.

- **[B] D1-B1 permanece em `a86c1f8c`.** A sonda de 10.222 distingue corretamente
  faixa visível de fase de aplicação. `LandRequiredMerged` usa só as faixas
  visíveis para escolher o que pode escrever quando Gather já recolheu dados
  (`read_downloads.h:291–327,579–593`). A verificação posterior pode retirar
  a indicação de limpeza, mas não recupera os bytes já sobrescritos. Além
  disso, o chamado real passa a área alinhada de flush, potencialmente maior
  que o acesso que disparou a leitura (`gpu.cpp:499`, `vk_rasterizer.cpp:6205–6232`,
  `buffer_cache.h:612–635`). **Fecha quando** o pouso distingue as faixas da CPU
  ainda visíveis e as em aplicação, inclusive durante a cópia, ou a leitura
  é revalidada fora da trava antes de entregar os bytes. Conferir sobreposição
  parcial, aplicação disjunta e acesso curto em área maior. Preservar CPU na
  interseção e entregar GPU na parte disjunta.
- **[B] DMA em `5982c380`.** A troca de palavras por bytes na consulta de registro
  está certa, mas habilita a aceleração para um caso em que o endereço inicial
  não representa a faixa toda. `DMAClear` traduz o início e limpa uma faixa
  contígua de dispositivo (`buffer_cache.h:1557–1586`). Em um clear de oito
  palavras começando 16 bytes antes de uma fronteira de registro, a consulta
  antiga perde uma página de dispositivo adjacente registrada. A nova a
  encontra. Se a próxima página virtual do clear aponta para outro lugar,
  a limpeza por GPU atinge a página adjacente errada. A cópia em RAM segue o
  mapa real, mas o sucesso da aceleração suprime o aviso por segmentos
  (`maxwell_dma.cpp:101–118`). **Fecha quando** o caminho acelerado provar a
  continuidade de toda a faixa, como em `vk_rasterizer.cpp:7676`, ou limpar
  por segmentos. Testar a travessia descontínua com três páginas distintas,
  incluindo a adjacente que não pertence ao destino. A sonda confirmou o novo
  ramo com mapa simulado. O caminho contíguo continua usando o tamanho em bytes.
- **[B] UB2-A, no produtor auditado com `4d29c416`, introduzido em `a27a74c6`.**
  Os novos avisos de semi-flush e dos caminhos quietos cobrem os pontos do
  diff. A redução QMD sem destino fixado ainda publica no início da página:
  `GpuToCpuAddress(addr, size)` retorna a base da primeira página mapeada
  (`memory_manager.cpp:377–388`), enquanto a escrita usa o endereço com
  deslocamento (`kepler_compute.cpp:370–385`). O dreno de uniformes pode
  continuar correto por arredondar a página inteira, mas o histórico exato
  e a notificação de acquire recebem o endereço errado. A sonda com o corpo
  real da tradução confirmou que `0x1180` avisa `0x10000`, em vez de
  `0x10180` no mapa simulado. **Fecha quando** o endereço observado na escrita
  alimentar ambos os avisos, inclusive o caso sem destino fixado em palavra
  não alinhada à página. Manter a época conservadora se a tradução mudou.
- **GR1, `939d342d`, aprovado.** Esquecer as páginas quando deixam o cache
  permite emitir o novo rearme. A rodada já teve zero divergências de buffer.
  Como a cobertura de imagem foi zero, GR2 ainda aguarda seu teste integrado.
- **Hash, `875a25ea`, aprovado como experimento.** Desligado mantém o hash
  anterior. A chave é lida na inicialização do pool, e o braço ativo tem
  identificação no log. Queda de despejos e mais bytes reaproveitados no FE
  ainda resultaram em cauda dividida (10.222, `perf-ledger.md` §2). Manter o
  A/B com ordem invertida antes de decidir. O teste da chave ainda custa um
  ramo nas consultas do pool, até a promoção ou retirada.
- **Atrasos, `46fc118b`, aprovados como diagnóstico.** Com zero há leitura e
  ramo nos pontos instrumentados, sem consulta de relógio no laço. A
  interferência é declarada na abertura e os braços foram excluídos da
  comparação normal. **[D]** A linha de configuração identifica o atraso
  pedido, e a execução depende da rota. Ler contagem de trabalho efetivo
  da thread na rodada, em especial sem split ou sem posts de render. O
  atraso da fence acontece por fence liberada, depois da espera real.

**Rodou.** Leitura dos seis diffs e dos chamadores, conferência da reprodução de
D1 em 10.222 e sonda C++ com o tradutor real extraído e dois cenários de endereço.
Testes relatados em 10.221 e rodadas Windows em 10.221–10.222. Correções acima e
suas reproduções integradas ainda pendentes.

### 10.224 Parecer dos deltas de D1, DMA e QMD sobre `07733cc8` (revisor, 2026-12-04)

**Veredito.** D1-B1 segue bloqueado. DMA esparso e aviso QMD aprovados no diff
para os casos de 10.223. Build integrado e rodada em jogo pendentes.

- **[B] D1-B1, `a44d2ad0`.** Publicar as faixas em aplicação fecha a janela que
  já está aberta antes da cópia. O recorte do acesso também evita tratar a área
  inteira como pedida. Resta a janela durante a cópia. Em 10.222 o Ocarina
  registrou até 8 sobreposições detectadas após a cópia e 10 ocorrências de
  Gather durante a cópia por relatório. Na sonda com os dois caminhos de pouso
  do diff, a CPU grava `e1 e2` antes de a cópia em andamento sobrescrever aqueles
  bytes. A RAM termina em `11 22 33 44`, em vez de `e1 e2 33 44`. O
  caminho retira a marca de limpeza, mas a leitura segue sem nova tentativa
  (`read_downloads.h:486–512,590–657`, `gpu.cpp:541–561`). O teste do diff
  para Gather durante a cópia abre a janela depois de copiar os bytes e
  verifica apenas a marcação (`read_downloads.cpp:1073–1106`).
  **Para o planejador:** parar as correções baseadas só na verificação posterior.
  Auditar a ordem entre a escrita da CPU, sua aplicação e a entrega ao leitor.
  Eu manteria a antecipação onde essa ordem é garantida. Para o pedido em
  conflito, usaria a rota que aplica primeiro as escritas da CPU e só então
  entrega o trecho ainda devido pela GPU, fora da trava longa. O caminho de
  recuperação também precisa dessa garantia quando houver outro Gather,
  inclusive no limite de tentativas. O teste de fechamento deve escrever
  efetivamente dados concorrentes, exercitar o caminho normal e o em lote,
  e comparar os quatro bytes no leitor.
- **[D] Custo de D1.** A publicação copia as faixas e acrescenta uma trava a
  cada lote não vazio, inclusive fora do aproveitamento de cópias antecipadas
  (`gpu.cpp:200–270`, `gpu_dirty_memory_manager.h:424–458`). Medir no FE,
  especialmente tempo da GPUBack, espera do leitor e cauda. Se o custo
  aparecer, publicar apenas nos modos que consomem as faixas e reaproveitar o
  armazenamento do lote. Sem queda medida nesta revisão.
- **DMA, `cee8ec0e`.** A prova de continuidade e o clear por segmentos
  fecham o caso de página adjacente alheia registrado em 10.223.
  **[D]** Se um comando de quatro bytes começar em `0x1ffe` e alcançar uma
  página descontínua registrada, o segmento pode ter tamanho múltiplo de
  quatro e começar no meio do padrão. A sonda produziu `11 22 33 44` no
  cache simulado e `33 44 11 22` na RAM nesse segmento
  (`buffer_cache.h:1577–1622`, `maxwell_dma.cpp:101–117`). O emulador recebe
  o endereço cru nesse ramo. Falta confirmar que comandos de jogo ou o
  hardware admitem esse alinhamento. Ao confirmar, preservar a posição do
  padrão a partir do início do comando ou desviar o comando inteiro para a
  escrita coerente antes de alterar o cache.
- **QMD, `a63f3879`.** A publicação para uniformes e acquire agora usa o
  deslocamento da palavra, com época conservadora para tradução instável ou
  sem continuidade. Fecha o endereço incorreto de 10.223
  (`guest_write_notice.h:56–71`, `kepler_compute.cpp:371–385`).

**Rodou.** Três diffs e chamadores revisados. Sonda C++ com os corpos do pouso
individual e em lote e de `DMAClear`, com faixas, mapa e memória simulados.
Reproduziu a perda de bytes em D1 e a divergência de padrão na borda do DMA.
Os contadores Windows de 10.222 registraram as janelas de D1, sem identificar
os bytes entregues ao jogo.

### 10.225 Parecer de D1-B1 sobre `f9d2d0c9` (revisor, 2026-12-04)

**Veredito.** D1-B1 aprovado no diff para a entrega concorrente coberta em
10.224. Sem [B] novos. Validação integrada e orçamento de desempenho no Windows
em aberto.

A escrita em RAM e o pouso individual ou em lote agora obedecem à mesma
ordem. Uma escrita já iniciada termina antes de o pouso consultar os dados.
Uma escrita que chega durante a cópia aguarda e grava depois. Esperar a
publicação de Gather antes da cópia preserva as faixas já recolhidas.
A espera pela GPU fica fora da exclusão (`memory.cpp:1224–1232,1309–1338`,
`buffer_cache.h:1059–1110,1274–1330`, `vk_rasterizer.cpp:6252–6266`).
A sonda independente completou 500 rodadas com dois escritores simultâneos,
um dedicado e um compartilhado, e um pouso. O relato do codador também cobre
conteúdo em RAM nos dois modos, Gather ainda sem faixas e três mutantes da
exclusão (57ccce11). A sonda usou o gate real com RAM simulada.

- **[D] O custo muda de lugar.** A publicação das faixas deixa de copiar o
  lote. Em contrapartida, as escritas da CPU em páginas de cache passam a
  fazer operações atômicas, e um pouso pode segurar até as escritas de
  páginas disjuntas enquanto consulta os gerenciadores, aguarda Gather e
  copia. O lote reduz a frequência de entrada e pode aumentar a maior
  pausa. Medir cauda, espera dos núcleos convidados e tempo de GPUBack no
  FE e no Ocarina, pela mesma janela de 10.222. Se a espera aparecer,
  encurtar a exclusão e manter a publicação sem cópia antes de discutir
  proteção por faixa (`landing_write_gate.h:25–87`, `buffer_cache.h:1274–1330`).
  OpenGL ainda entra no gate pela política solicitada, enquanto a GPU
  escolhe `fence` efetivo. Vale alinhar a condição da CPU com a condição
  efetiva do backend (`memory.cpp:1310–1319,1416`, `video_core.cpp:52–66`).
- **[D] A recuperação síncrona está sem gatilho no fluxo coberto.** Os dois
  pousos esperam a publicação e passam o estado sem Gather pendente. Nos
  dois casos, a marca que aciona a nova tentativa só pode surgir no descarte
  de pedido sob Gather pendente. A proteção aprovada vem da ordem da
  escrita com a cópia. Simplificar o caminho extra ou exercitar de ponta a
  ponta um gatilho real antes de depender dele (`read_downloads.h:397–414,591–612`,
  `gpu.cpp:490–550`). O download síncrono antigo do coletor de buffers
  continua um caminho separado. Só reabrir esse caminho com ocorrência
  própria (`buffer_cache.h:207–220,4957–5024`).

**Rodou.** Revisão da integração e sonda C++ concorrente com o cabeçalho real.
O build MSVC/Vulkan e o funcionamento, a imagem e a cauda em jogo seguem na
fila do Windows.
