# Estudo do caminho crítico do Ocarina

O que vale é a seção 8, o estudo 2 (2026-11-23, sobre `99a68c06`): a conta do quadro, o caminho quente, as paradas da
Frente contra o Lichii e o plano SL. **Resultado do plano:** as políticas SL fazem o que deviam e o quadro não baixou
(`draw-path-plan.md` 32.156 e 32.157); as previsões de 8.6 estão retiradas em 8.8, e o passo seguinte é o BAL
(`draw-path-plan.md` 32.160 e 32.161). O estudo 1 (2026-11-21, sobre `824fb44e`: seções 1 a 7, com o grafo do quadro,
a árvore de gargalos que virou os Blocos Críticos 1 a 4 e a auditoria do Bloco 1) está no registro
`history/critical-path-study-record.md`; o que dele caiu está em 8.8.

| Item | Estado | Onde |
| --- | --- | --- |
| CP-0 a CP-5 | estudo 1: `encerrado`; os Blocos Críticos 1 a 4 saíram dele e foram medidos (`draw-path-plan.md` 32.115) | registro, 1 a 7 |
| CP-7 | estudo 2: passo travado entre Frente e Trás, o que o Lichii faz em cada parada e o plano SL-0 a SL-6; plano medido sem ganho de quadro | seção 8 |

## 8. Estudo 2 (2026-11-23): o quadro em passo travado e o que as referências fazem em cada parada (CP-7)

Feito pelo planejador depois que o lote XP falhou (`draw-path-plan.md` 32.145, 32.146). As seções 1 a 7 são o estudo de
2026-11-21 sobre `824fb44e`; o que delas caiu está em 8.8. Jogo: Ocarina, sacada, parado, `gpu_accuracy=Low`.

**Fontes.** Build `99a68c06`: logs com stats `095412` (Base) e `095246` (Combo), as seis partidas da Etapa 0, os perfis
de CPU sem stats `095547` (Base) e `100521` (Combo), os CSVs e as capturas do `CvTrace` (Combo, janela de 105 ms), tudo
em `docs/logs/2026-11-22-*/`; as medidas de ETL e do `idle` do Auditor Extra e as leituras de Argon e Astra em
`PlanoCompartilhado.md`; a captura do kernel `vibeden_2026-11-22_123722` (Combo, 1,67 s, 37 quadros; o zip está com o
usuário), relida aqui com `tools/etl-ledger`, e os pontos de espera nomeados pelo usuário com o PDB. Código: o nosso no topo do `dev` e `xLichx` `1d471c6`, lidos por três subagentes e conferidos
pelo planejador nas linhas citadas em 8.4. **Grau:** os números por quadro são medidos, uma partida por braço, mediana
das seis últimas janelas de 4 s, divididos pelo FPS da janela; o que é hipótese está dito.

### 8.1 A conta do quadro (medido)

| Por quadro | Base, com stats (37,3 ms) | Base, sem stats (36,1 ms) |
| --- | ---: | ---: |
| Trás (E): trabalho | 29,1 ms "ocupada" | 23,3 ms em `Execute` (perfil) |
| E: sem trabalhar | 8,2 ms (5,8 dormindo, 2,4 em giro; 879 paradas) | 9,0 ms fora da CPU e 3,2 ms em giro |
| Frente (F): parada em dreno, esperando o E | 16,0 ms em 121 drenos | (4,5 ms só de giro visível no perfil) |
| F: parada na espera forçada de fence | 5,0 ms em 7,1 esperas de 0,69 ms | — |
| F: listas escritas pela GPU | 2,8 ms | — |
| F: esperando o jogo | 0,0 ms | — |

- **Reproduzido numa segunda partida** (`220158`, `fa696baa`, Base com `keep`, 40,4 ms com stats): 118 drenos e 18,9 ms
  de F parada por quadro, fence 4,9 ms em 7,3 esperas, E parado 8,3 ms, 122 acquires. A conta é a mesma.
- **A F nunca espera o jogo.** O quadro é o caminho da F: trabalho, mais esperas pelo E, mais esperas pela GPU.
- **O trabalho do E já é o quadro das referências de uma thread de trás.** Fritchii com o render thread desligado: 41
  FPS, 23,0 ms de trás num quadro de 24,4 ms (Extra, `PlanoCompartilhado.md`). Lichii: 43 FPS. Aqui: 23,3 ms de
  trabalho num quadro de 36,1 ms. **A distância é tempo sem trabalhar, não trabalho.**
- **Tetos da Etapa 0 (com stats):** sem gravar draws, 26,7 ms (E 14,8; a F sozinha ocupa 22,9); sem draws nem
  dispatches, 18,5 ms (F 16,2). Com o E de graça o quadro ainda seria ~22 ms: trabalho da F 14,4, fence 5,0, listas 2,7.
- **Combo (`095246`, 41,8 ms com stats):** E dormindo 8,7 ms; F em dreno 16,5 ms, em fence 5,3 ms, **em listas 5,3 ms**.
  As capturas confirmam as listas: na janela de 105 ms a F tem três blocos de E/S de 8 a 9 ms, um por quadro, em
  `WaitSubmittedListCopyTick` (`anexo-cv-18112-wait-list-copy-9ms.png`); na captura inteira são 1,45 s em 10,56 s,
  5,3 ms por quadro.

**Conferido no kernel** (ETL do Combo, 37 quadros de 45,2 ms com o profiler; trocas de contexto e quem acordou quem):

| Por quadro | ms |
| --- | ---: |
| E dormindo, acordado pela F | 11,55 |
| … enquanto a F esperava a thread de fences (a espera forçada: 5,0 por quadro, mediana 1,04 ms) | 5,62 |
| … enquanto a F esperava uma interrupção (espera no driver; 0,8 por quadro acima de 2,2 ms, até 9 ms) | 3,93 |
| … enquanto a F estava na CPU | 1,04 |
| F dormindo, acordada pelo E (drenos) | 10,51, com o E na CPU em 9,70 |
| F e E fora da CPU ao mesmo tempo | 11,30 |

- **No Combo, 83% da fome do E é a F presa na GPU:** fence forçado e espera no driver. Um quarto do quadro passa com as
  duas threads dormindo. Bate com o que o Extra leu da mesma captura (11,4; 6,0; 6,7 ms).
- **O dreno em si não é tempo morto:** em 92% dele o E está trabalhando. Ele custa pelo passo travado (giro do E:
  3,2 a 3,6 ms no perfil), não pela espera da F.
- **Pontos de espera nomeados com o PDB de `99a68c06` (usuário):** dreno em `GpuSplit::WaitForPosition`
  (`gpu_split.cpp:391`) chamado de `ProcessSemaphoreTriggerMethod` (`puller.cpp:545`), `CanResumeNativeAcquire` (`:431`) e
  `ProcessGpuWrittenEntry` (`dma_pusher.cpp:510`); espera forçada em `SignalFence` (`fence_manager.h:183`) vindo de
  `ForceFencesForAcquire` (`puller.cpp:277`, chamado em `:592`); corte de lista em `WaitListCutSlow` (`gpu_split.cpp:422`);
  o E no laço (`gpu_split.cpp:645`, `:688`) e em `Channel<64>::Park` (`render_thread.h:511`). A espera longa no driver
  não está nessa lista: pela pilha do `CvTrace` é `WaitSubmittedListCopyTick` (hipótese para o ETL).
- **Não conferido no kernel:** a Base. A captura da Base que o Extra leu não foi relida nesta sessão.

### 8.2 O caminho quente (medido, perfis sem stats, ms por quadro)

| Thread | Na CPU | Onde |
| --- | ---: | --- |
| E, Base | 27,1 | giro do laço 3,2; `Execute` 23,3: `Maxwell3D` 17,9 (`ProcessDraw` 13,8, dos quais `ConfigureSplitImpl` 10,8), compute 2,8 (`DispatchCompute` 1,6), reports 1,0 |
| F, Base | 18,1 | giro em `WaitForPosition` 4,5; `DmaPusher::Step` ~8; macros JIT e `FrontWrite` 4,7 |
| VulkanWorker, Base | 12,0 | driver; serial até o present |
| E, Combo | 27,2 | giro 3,6; `TryPostDraw` 10,9; compute 4,0 |
| R, Combo | 21,1 | giro 10,3; `PlayDraw` 9,3 |

O caminho quente do E é o draw (59% do trabalho), como já se sabia. Não é ele que explica os 12 ms de distância.

### 8.3 Por que o E fica sem trabalhar: passo travado

O jogo faz **120 acquires de semáforo por quadro**. Em 44 a F responde sozinha. Nos outros ela para:

| Por quadro (Base) | Quantos | Por que a F para |
| --- | ---: | --- |
| "maior ou igual" sobre liberação de compute ainda na fila do E | 51 | a F não anota liberação de QMD disparado por sinal (PCAS) |
| "igual" com o alvo já publicado pelo E | 15 | regra `C3-E1-B1`: publicado não responde igualdade |
| "igual" ainda não publicado, e outros | 7 | espera legítima |
| rechecagem de canal suspenso | 33 | toda rechecagem de igualdade drena (`OnPoll`) |
| corte de lista | 9 | leitura de volta da lista escrita pela GPU |

A F é duas vezes mais rápida que o E e nunca abre vantagem: para a cada 0,3 ms. O quadro vira a soma dos trechos em
vez do máximo das duas threads. E 7 vezes por quadro as duas param juntas 0,69 ms na espera forçada de fence, que
não atende acquire nenhum (`ready after releasing fences 0/s`): serve só para entregar downloads ao jogo.

### 8.4 O que o Lichii faz em cada parada (verificado)

| Parada | Aqui | `xLichx` `1d471c6` |
| --- | --- | --- |
| Espera forçada no acquire não atendido | `FenceManager::WaitPendingFences` chama `SignalFence(func, true)`: o aviso entra atrás de todos os fences e a F espera a fila inteira (`fence_manager.h`; commit `3599d2e7`) | abaixo de `High` o aviso roda na hora: fence vazio pulado ou `if (!delay_fence) func()` (`fence_manager.h:105`, `:136-138`, `:163-184`). **A F não espera a GPU** |
| Quem garante a ordem entre download e liberação | a própria espera forçada; a liberação marcada como fence roda na hora (`SignalFenceCoalesced`, `query_cache.h` `is_synced`) | a liberação marcada como fence **sempre** vai atrás de um fence próprio, em fila (`query_cache.h:399-402`, `fence_manager.h:89-97`) |
| Canal suspenso | sem aviso: `sleep_for(1 ms)` com a fila vazia (`gpu_thread.cpp`, laço da F) | evento: latch na escrita acorda a F; sondagem de 20 µs por 500 µs, depois sono de 500 µs (`gpu_thread.cpp:102-178`; `nx2.h:485-503`, `:654-672`) |
| "maior ou igual" sobre QMD | sem nota para QMD por sinal (`kepler_compute.cpp`, 0xae a 0xb0 vão direto ao anel; `puller.cpp:647-648`) | a F roda o escalonador de QMD numa tabela própria e anota o valor ao enviar (`front_qmd.h`; `puller.cpp:131-175`, `MetByQueued`) |
| Report 3D e semáforo de cópia | sem nota (`ClassifyReportQuery` e `NoteUnknown` sem chamador) | anotados ao enviar (`maxwell_3d.cpp:1760-1786`, `dma_pusher.cpp:1106-1125`) |
| Igualdade | drena; na rechecagem, a cada volta | drena também (`puller.cpp:135-138`); a espera é pelo latch |
| Lista escrita pela GPU | lê de volta (corte, `Finish`, cópia) | marcadores e despacho indireto (`nx2_list_indirect.h`) |

### 8.5 Por que os experimentos anteriores falharam

- **`native_acquire_fences=idle` (V1):** ganho real (Base 36,1 → 32,6 ms; Combo 39,6 → 34,1 a 34,7 ms; Extra), imagem
  quebrada. Tira a espera sem pôr a liberação atrás do fence: o jogo lê o download cedo.
- **XP-2 `direct`:** +15 ms e geometria sumindo. Verificado: sem dreno, o canal suspenso cai no `sleep_for(1 ms)` da F,
  7 vezes por quadro. Hipótese para a imagem: a leitura direta valia também para igualdade, que a referência nunca
  responde por leitura.
- **XP-1 `posted`:** adiava a liberação só com download pendente, sem fence próprio, e o pouso na thread de fences não
  publicava. Travou. Causa não fechada; compatível com o estado final: report adiado descartado em silêncio em
  `QueryPublication::FinishReport` (`Invalidated` ou `Suppressed`), o que fere `AGENTS.md` 5.1.
- **Em comum:** cada um portou uma peça. Na referência as quatro primeiras linhas de 8.4 são um mecanismo só.
- **Erro de processo:** o latch (Argon, `C3-Latch`) e a entrega sem espera (Extra, item 1) estavam pedidos desde
  2026-11-22 e entraram num desenho grande que parou em revisão (32.116, 32.117).

### 8.6 Plano (ordem por teto medido; previsões são hipótese)

| Passo | O quê | Teto ou evidência | Previsto | Derruba |
| --- | --- | --- | --- | --- |
| SL-0 | build PGO do MSVC, sem código (`tools/windows/`) | nunca medido; pedido do Extra | −1,5 a −3 ms no trabalho do E | ganho abaixo de 1 ms |
| SL-1 | F acordada por evento em vez de `sleep_for(1 ms)` | pré-requisito; hoje 0,03 ms por quadro | ~0 sozinho | — |
| SL-2 | liberação marcada como fence atrás de fence próprio, e acquire sem espera forçada (as duas primeiras linhas de 8.4 juntas) | `idle`: 3,5 ms Base, 5 ms Combo, medido | Base 36,1 → 32 a 33 ms | brilho ou vegetação; menos de 2,5 ms |
| SL-3 | latch para canal suspenso (rechecagem sem dreno) e igualdade respondida por publicado igual à memória | 33 + 15 drenos, 7,5 ms de F | Base −1 a −2 ms; Combo mais | canal preso (alarme de 2 s) |
| SL-4 | notas da F para QMD por sinal, report 3D e cópia | 51 drenos, 7,3 ms de F | Base −1 a −2 ms; Combo mais | `acquire_answer=verify` com erro |
| SL-5 | listas sem leitura de volta | Combo: 3,9 ms de tempo morto no kernel (5,3 ms de F nas stats); Base 2,8 ms e `Finish` 1,1 ms no E | Combo −3 a −5 ms | imagem; `gpu_list_reads=verify` |
| SL-6 | trabalho do E: resto da camada 2 e equilíbrio entre E e R (o reaproveitamento de draw caiu: 0,0% de repetição, `draw-path-plan.md` 32.148) | E 23,3 ms; Fritchii E 16,7 e R 16,6 | Combo rumo a 20 ms | — |

- **Base:** 36,1 → ~28 ms (35 a 36 FPS) com SL-2 a SL-5; o limite passa a ser o trabalho do E (23,3 ms, 41 a 43 FPS,
  o que as referências fazem com uma thread de trás).
- **Combo (38,2 ms com a camada 2):** → ~24 a 26 ms com SL-2 a SL-5; 50 FPS pede o E em ~18 ms (SL-6).
- **Ordem pelo tempo morto do Combo no kernel:** fence 5,6 ms, driver e listas 3,9 ms, passo travado ~4 ms. O SL-5 é o
  maior porte (1.158 linhas na referência) e tem a divergência `094916` aberta; por isso vem depois do SL-3, que é pequeno.
- Cada passo atrás de política desligada por padrão (`AGENTS.md` 4.1), um por build quando der, com "previsto X,
  medido Y" depois da partida.

### 8.7 Onde este estudo pode estar errado

- Uma partida por número; stats inflam o E em ~6 ms; o `CvTrace` e o ETL são do mesmo dia, janelas curtas.
- Os 43 FPS do Lichii e os 41 do Fritchii sem render thread são relatos de partidas do usuário e do Extra, não medidos
  nesta sessão; a configuração de fence deles não foi conferida (abaixo de `High` o Lichii não espera; em `High`, espera).
- **`uniform_stream_reuse=keep` foi isolado depois** (`draw-path-plan.md` 32.148): sem stats, 37,2 ms com e 36,9 ms sem.
  Sem ganho demonstrado; o +2,5 ms de `220158` era custo da estatística.
- O `idle` é teto: com a liberação atrás do fence o jogo espera onde precisa, e parte dos 3,5 ms pode voltar.
- A leitura do gargalo já mudou cinco vezes nesta semana. O que derruba esta: SL-2 com a imagem certa ganhar menos de
  2,5 ms nos dois braços.

### 8.8 Retirado

- **As previsões de 8.6 (medido em 2026-11-23, `draw-path-plan.md` 32.156):** com SL-1 a SL-5 ligados a Base ficou em 34,7
  a 36,0 ms contra 36,2 a 37,7 ms do controle, e o Combo em 37,2 contra 37,4 ms. Os travamentos foram corrigidos e a
  imagem está certa, mas o ganho previsto (Base ~28 ms, Combo 24 a 26 ms) não apareceu. O que o estudo mediu como tempo
  morto não voltou ao quadro quando a espera forçada saiu; o porquê não foi medido.

- Das seções 1 a 7: "na Base cortar trabalho do E quase não reduz o quadro" (reduz; Argon); as previsões de 42 a 48 e
  55 a 60 FPS; o Combo como braço principal antes de a Base esgotar.
- De `draw-path-plan.md` 32.116: o escalonador de QMD na F como último item condicional (1D). Vem depois do fence e do
  latch, não por último.
- Do planejador, dito ao usuário em 2026-11-23: "o QMD na F era o primeiro item". Na Base o quadro acompanha o E
  (Extra); a primeira alavanca é a espera de fence, como Extra e Argon já tinham dito.
