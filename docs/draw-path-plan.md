# Caminho do draw: plano

Plano do trabalho grande de desempenho na thread de trás: o draw guardado, as escritas de registrador em bloco e os
custos fixos por draw. A ordem entre este e os outros itens está em `plan.md`; a medida que o motiva, em
`speed-round.md` V10.1 a V10.6. Estado: **rascunho para o usuário e para o revisor**; nada daqui foi ao codador além
da medida (DP0). Revisão arquitetural de 2026-11-14: separação de responsabilidades, Regra da Dependência e camadas
concêntricas (3.1 a 3.3). São requisitos propostos para o desenho fechado; não há ganho nem integração demonstrados.
As versões anteriores das seções 2 a 7, 9 e 10, e as seções 11 (E2a, desenho), 12 (DT) e 29 (desenho inicial de PD-2),
estão em `history/draw-path-plan-record.md`.

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| DP0 | medida: contadores do caminho do draw e simulação das formas de guardar | `encerrado`: rodada e recorte por tabela lidos (7.3) | 7.3 |
| DP1 | geração por slot nos caches (view, imagem, sampler, buffer) | `em desenho` | 4.2, 7 |
| DP2 | draw guardado, seção de texturas | `em desenho`, adiado: o recorte por tabela só passa o portão no Ocarina (7.3) | 4, 7.3 |
| DP3 | draw guardado, seções de storage e de buffers | `em desenho`; espera DP2 no Windows | 4.4, 7 |
| DP4 | uniformes: cópia de bytes iguais pulada; tradução do endereço | `aberto`; espera DP0 | 6, 7 |
| DP5 | escritas de macro em bloco | `em desenho` (pré-desenho em `ocarina-walk-design.md` 5); espera DP0 | 5, 7 |
| DP6 | custos fixos por draw (filtro do `FlushCaching`, chave do pipeline, LRU) | `aberto`; espera DP0 | 6, 7 |
| E2a | escritas do jogo: a resposta "segurada" sem a trava dos caches | medido no FE (15): ~10% sem estatísticas; padrão `mirror` no `dev` (`35d99b41`); diff `aprovado`; A/B devido | 11, 15, 28 |
| DT | arrays de tabela de textura em descriptor set próprio, guardado por array | `parado` (rascunho no registro, 12) | registro 12 |
| GW | medida: esperas de GPU fora da trás por origem | `encerrado`: são fences da frente (15) | 13, 15 |
| MD | leituras de memória de macro sem o dreno (desenho próprio) | padrão `snapshot` no `dev`; medido (19): 93% sem dreno, ~1 FPS no Ocarina, FE 25 → 28 junto com `mirror`; resíduos como deixa MD-D2; promoção usa `drain` | 14, 14.4, 29.5 |
| ED | declaração do que cada entrada do anel escreve, como tabela única para MD, UM e barreiras | `aberto`; primeira versão: a tabela do relato de MD-0 (registro, 14.2) e as classes de 14 | 3.4 |
| FA | arena por quadro para os temporários por draw da trás | `aberto`; localizada, depois dos protótipos | 3.4 |
| CL1 | cortes locais 1 (`draw_shortcuts`) | medido (19): 0 diferenças; o preparo do draw é caminho crítico (21), ganho em quadro a medir no A/B | registro 18.2, 18.4; 19, 21 |
| GC | leitura de relógio do jogo sem as barreiras (`guest_counter_read`) e contadores dos callbacks por núcleo | medido (21): o núcleo 0 gira em espera, 8 milhões de leituras/s; A/B de `plain` contra `fenced` devido | 19.1, 21 |
| ID | invalidação que não muda nada sem as duas travas (`quiet_invalidations`) | medido (22): 0 divergências; trás −2,7 ms por quadro entre builds; A/B no mesmo build devido | 20.1, 20.4, 22 |
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional (26.2); PD-2 E1–E3 `aprovado`; E4 `aprovado` (B8 fechado, 29.21); **E4e (`handle_tables`) `bloqueado` (PD2-E4e-B1, 31.2); E5 `aprovado` (B1 32.5; B3/B4' 32.9); AUD-B1/AUD-D1..D7 e Lote 4 `aprovado` (32.58, 32.59); Bloco Crítico 1: diff `aprovado` (32.87), Windows pendente; Bloco Crítico 2 `aprovado` para o codador (RT-M1 32.73, PD2-WFI 32.82)** | 24, 29 (registro), 31, 32 |
| C-3 | acquire respondido sem dreno (`acquire_answer`) e políticas `front_publish` / `quiet` | `verify` 0/0/0/0 e `noted` −3,1 ms em `71204fc` (30.7); `back-idle` −4,8 ms; `quiet` −2,0 ms; previsão de QMD na frente `retirado` (0–3/s); padrões virados no `dev`; `noted` `bloqueado` por C3-B3 (30.8); `back-idle` e `quiet` aprovados para `dev` | 27.1, 30–30.7 |
| CLH | conserto do `command-list-harness` no `dev` | `aprovado` no lote mecânico; harness restabelecido (30.8) | 33 |
| AFF/JCLK | afinidade de threads da GPU (`gpu_thread_placement`) e `CNTPCT` inline no Dynarmic | AFF e JCLK `aprovado` (34.5), ambos opt-in; validação Windows e A/B pendentes | 34 |
| RF | leitura do jogo em página de cache sem o caminho lento | `encerrado`: desligar `use_reactive_flushing` piora e quebra a imagem; as leituras são laço de espera | 20.2, 21 |
| RR1 | escritas de registrador 1 (`ring_shortcuts`) | medido (25): 0 divergências e nenhum ganho em quadro; fica como economia de travas | 23, registro 23.1, 25 |

## 1. Problema (medido; Ocarina parado na sacada, `dev` `3e19b3f`, partida `105948`, uma partida)

- A trás trabalha ~42 ms num quadro de 51 ms: **preparar o draw 19,9 ms** (7,96 µs × 2.521 draws) e **aplicar
  escritas de registrador 10,3 ms** (~45 escritas de macro por draw); clear 4,4, compute 3,6, upload inline 2,7.
- No draw, em µs: ler handles 1,50; resolver views 1,13; ligar uniformes 1,12; localizar buffers 0,89; storage 0,80;
  descritores de imagem 0,56; invalidações acumuladas 0,55; o resto 1,41.
- A cadeia frente/trás é quase serial (`perf-ledger.md` 8.5): cada microssegundo da trás entra no quadro. A referência
  faz o mesmo trabalho com ~10,4 µs por draw contra 15 a 17 aqui (`perf-ledger.md` 2, "Noite de 2026-11-12").
- **Varia com a cena e com o jogo:** as tabelas de handle repetem os bytes em 100% dos downloads na sacada e em 0% na
  cabana (`findings.md`); o FE liga bancos de ~2.950 entradas. Nenhuma decisão daqui se apoia num jogo só.

O levantamento "o que existe e o que falta" (rótulo 2) e os rascunhos de DP5 e de DP4/DP6 (rótulos 5 e 6) estão no
registro; os itens seguem no quadro acima.

## 3. Princípios, e o mecanismo que cada um vira

Os do usuário (2026-11-14): confiável, fácil de adaptar e de mudar, veloz; velocidade é a prioridade e, onde houver
colisão medida, uma política escolhe (`AGENTS.md` 4.1). Mais `architecture-plan.md` 0, 2.1 e os contratos de 2.2.
A revisão aplica os princípios do texto anexado ao emulador, preservando a semântica de comandos e os donos existentes.

| Princípio | Decisão proposta | Custo e prova exigida |
| --- | --- | --- |
| Separação de responsabilidades | armazenamento possui os dados; funções decidem validade; caso de uso coordena; adaptadores executam efeitos | inventário de efeitos e teste diferencial, incluindo a ordem |
| Regra da Dependência | dependências de código apontam para dentro; contratos pertencem a quem precisa deles | núcleo compila sem Vulkan, caches concretos, logger ou registro L4 |
| Camadas concêntricas | regras e valores no centro; caso de uso, adaptadores e composição ao redor (3.1) | nenhuma nova hierarquia virtual obrigatória no caminho quente |
| Validade por conteúdo | acerto compara bytes efetivamente usados e gerações, não só notificações | custo da captura/observação/validação medido; ~0,1 µs é hipótese, não orçamento confirmado |
| Semântica única | falta e modo `off` usam o mesmo construtor; `verify` usa esse caminho como referência | regra nova entra uma vez, com captura automática das dependências |
| Identidade estável | índice e geração por slot, com domínio do cache/canal | custo por slot e por consulta medido; wrap/reuso sem aceitar identidade antiga |
| Localidade e limite | blocos contíguos limitados; estado explícito entregue às funções | teto por pipeline e sessão; sem alocação por draw após aquecimento |

### 3.1 Camadas concêntricas e direção das dependências

Os círculos abaixo descrevem **dependência de código**. L0 a L6 de `architecture-plan.md` 3 descrevem áreas funcionais;
não são níveis de inclusão nem uma sequência para este draw. Memória, sincronização e apresentação continuam com seus
contratos e donos; não são substituídos por estes círculos.

| Círculo (de dentro para fora) | Responsabilidade | Pode conhecer | Não pode conhecer |
| --- | --- | --- | --- |
| Núcleo de regras e dados | valores do estado, testemunhas, referências tipadas, comparação, motivos de falta e limites | tipos comuns, bytes possuídos, spans com validade delimitada | Vulkan, pipeline concreto, ponteiro persistente de host, cache concreto, locks, ambiente e log |
| Caso de uso do draw | escolher acerto/falta, chamar resolver, validar e aplicar; decidir descarte e modo `verify` | núcleo e contratos de leitura/recursos/execução que ele próprio define | `vk::*`, layout de descriptor buffer, internals dos caches e leitura de `EDEN_POLICY` |
| Adaptadores | capturar estado do motor; ler memória; resolver recursos; executar preparação, barreiras e emissão; formatar diagnóstico | contratos internos e implementações existentes de memória, caches e backend | decidir uma segunda regra de validade ou uma política por título |
| Composição e infraestrutura | conectar adaptadores, política efetiva, pipeline, armazenamento e fim de sessão | todos os contratos necessários à montagem | empurrar tipos concretos para a API interna |

Dependências de código permitidas: **composição → adaptadores → contratos do caso de uso → núcleo**; o caso de uso
também depende do núcleo. Uma chamada do caso de uso ao adaptador atravessa um contrato definido dentro: fluxo de
execução para fora não cria dependência de código para fora. Os adaptadores de memória, recursos e Vulkan são pares,
coordenados pelo caso de uso; não ganham dependências circulares entre si.

Aplicação mínima em C++: valores e funções/templates onde bastarem, contratos pequenos por capacidade. Injeção na
montagem por referência ou parâmetro de template; não exige interface virtual, service locator, novo ECS ou nova RHI.
Os nomes e arquivos dos contratos fecham por etapa após a revisão, reaproveitando os pontos da seção 2.

### 3.2 Fronteiras: dados, contratos e propriedade

| Fronteira | Entrada e saída propostas | Quem possui e o que garante |
| --- | --- | --- |
| Leitura com captura | estado/faixas solicitadas → bytes observados, dependências e condição de leitura | adaptador usa a autoridade atual de memória/coerência; cópia retida pertence ao pacote; não devolve ponteiro de host persistente ao núcleo |
| Consulta de recursos | referência tipada (domínio, índice, geração) → vivo/inválido e versão pertinente | cache possui slot e geração; consulta não prepara nem toca LRU; reuso, reset e troca de canal não ressuscitam referência antiga |
| Resolução | entradas observadas → descrição lógica da seção e testemunhas, ou motivo de não guardar | caminho atual, separado de seus efeitos por uso; criação de recurso permanece no cache e pode ter efeitos de manutenção |
| Aplicação | descrição lógica validada e contexto deste uso → resultado ou erro | adaptadores chamam as operações existentes de coerência e backend, na ordem exigida; erro nunca vira acerto |
| Observação | resultado/motivo → contadores e log | adaptador externo; o núcleo devolve valores, sem consultar `BackStats::Enabled()` nem o logger |

O pacote interno descreve referências, bindings, faixas e acessos de leitura/escrita em tipos neutros. Bytes de
`VkDescriptor*`, handles Vulkan, endereços e offsets com lifetime da API são artefatos do adaptador Vulkan, guardados
fora do pacote lógico. Seus carimbos próprios de validade e aposentadoria são obrigatórios se forem reutilizados.
Não se cria um IR gráfico universal: só se representa o necessário à seção otimizada.

O armazenamento é explícito e mutável; validar é função das testemunhas e dos fatos observados, sem I/O nem efeitos.
Obter fatos pode consultar memória e caches sob o contrato de leitura. Resolver e aplicar têm estado e efeitos nos
adaptadores; chamá-los de funções puras seria incorreto. A captura registra cada leitura sem impor despacho virtual.
A política efetiva chega como valor ao caso de uso; os círculos internos não leem variáveis de ambiente.

### 3.3 Regras de evolução e critérios arquiteturais

- Alterar Vulkan muda o adaptador e a composição; alterar a validade muda o contrato responsável e seus casos. Uma
  regra do hardware descoberta por um jogo entra no construtor/contrato existente, nunca em outro caminho por título.
- Dependências de uma seção são dados explícitos. DP2 não introduz frame graph para reordenar comandos: barreiras,
  feedback, aliases, queries e comandos continuam respeitando a ordem do hardware emulado.
- O desenho fechado de cada etapa lista tipos que cruzam fronteiras, donos, locks, lifetime, erro, caminho afetado
  e custo desligado. Falta de testemunha torna a seção não guardável e executa o caminho atual com motivo contado.
- A compilação dos casos reais do núcleo sem backend e o exame dos includes/assinaturas conferem a direção das
  dependências. Stubs de Vulkan ou réplicas da validação não provam essa separação.

## 4. O draw guardado

Adiado em 7.5 (o custo está nos draws com tabela e na cadeia, não na falta de memória do draw). O rascunho do
mecanismo (três operações, testemunhas, onde mora, seções, conferência e política) está no registro, rótulos 4.1 a
4.6; volta para cá se DP2 for retomado.

## 7. Etapas, portões e o que cada rodada decide

| Etapa | Classe | Portão (o que precisa estar medido) | Teto de ganho (hipótese; por draw, vezes a taxa de acerto) |
| --- | --- | --- | --- |
| DP0: contadores (V10.3) e **simulação** | localizada, só estatística | build MSVC do `dev` | nenhum; decide o resto |
| DP1: geração por slot | contrato (dono: os caches) | desenho revisto de identidade, descarte e wrap; comportamento de draw preservado | nenhum; habilita |
| DP2: seção de texturas | contrato | recorrência simulada ≥ ~50% em pelo menos dois jogos; contrato de leitura e efeitos fechado | ~2,7 µs |
| DP3: storage e buffers | contrato | DP2 limpo no `verify`; acerto simulado das seções | ~1,3 µs |
| DP4: uniformes | contrato (toca T4.3) | bytes iguais ≥ ~30%, ou falta por endereço dominante | ~1 µs |
| DP5: macro em bloco | contrato (comandos exatos) | parcela fora da máscara e corridas que paguem o bloco | (ns por entrada − ns no bloco) × escritas; até ~5 ms por quadro |
| DP6: custos fixos | classe por efeito; LRU/chave podem ser contrato; um commit por item | a linha de cada um e prova da semântica preservada | ~0,5 a 1 µs |

- **Simulação (o que falta em DP0):** com as estatísticas ligadas, por pipeline e por seção, uma lista dos últimos 8
  hashes distintos; a cada draw conta em que posição o hash atual estava (1, até 2, até 4, até 8, fora). Dá a taxa de
  recorrência estimada para 1, 2, 4 ou 8 resultados por pipeline. Mais a recorrência entre quadros (o hash apareceu no
  quadro anterior). É estimativa: colisão, testemunhas ausentes e recurso invalidado podem reduzir o acerto real;
  hashes iguais não autorizam reutilizar nada. Uma linha de log; o custo é da partida de medida.
- **Rodada de DP0:** Ocarina na sacada (a cabana saiu: usuário, 2026-11-14), FE na praça, Bananza na caverna, uma partida de cada com
  `EDEN_BACK_THREAD_STATS=3` e `EDEN_TEXTURE_TABLE_STATS=1`. Não valem como medida de velocidade.
- **Ordem:** DP0 agora; DP1 prepara-se em paralelo à medida, após revisão do seu contrato; depois o maior entre DP2
  e DP5 pela medida; DP3, DP4 e DP6 conforme portões. DP2/DP3 usam `verify`; demais etapas usam seu teste diferencial.
  Cada mudança de comportamento/custo pede build do usuário e A/B pertinente, no mesmo dia.
- **Portão arquitetural comum:** cada fechamento traz a matriz de fronteiras de 3.2 aplicada à seção, lista de efeitos
  em ordem, limites numéricos, erro, custo desligado e prova de que o núcleo compila sem backend. O plano continua em
  desenho até a revisão; DP0 já especificado abaixo continua somente estatística, sem implantar a arquitetura inteira.
- **Conta de teto, não previsão:** DP2 e DP3 a 80% de acerto, DP5 e DP6 no meio da faixa: ~12 a 15 ms dos 51 da sacada.

**DP0, resumo (leitura completa no registro, rótulo 7.3):** texturas e storage repetem em 75 a 98% dos draws contra o
último draw do mesmo pipeline, uniformes em 6 a 44% e o draw inteiro em 5 a 28%: seções sim, draw inteiro não. O tempo
de texturas está nos draws com tabela compacta (80% no Ocarina, 83% no FE; o Bananza não tem); só neles, o acerto é
54 a 70% no Ocarina e 23 a 45% no FE. Corridas de escrita de macro de ~2,2. O filtro do `FlushCaching` não se aplica
(100% dos lotes tocam buffer registrado).

## 13. Esperas de GPU por origem (GW)

Medida só de estatística, `entregue`: a linha `GPU waits off the back thread by origin` (nível completo, grupo `held`,
depois de `Back thread waits`) separa as esperas de `Wait(tick)` fora da trás por origem (fence, apresentação, runtime
do cache de buffers, outras) e as threads do jogo em `WaitForSyncOperation` por núcleo. A especificação e o relato do
codador estão no registro, rótulos 13 e 13.1; a leitura dos perfis sem estatísticas, no rótulo 7.4.

## 32. PD-2 E5: contagem de `CatchUpRender` e operações fora de draw postadas — desenho fechado (planejador, 2026-11-19; sobre `71204fc`)

- **Problema (verificado):** em 29.18, com `render_thread=on`, E alcançou R **23.000 vezes/s** (~1.500/quadro: ~830 empréstimos + ~660 entradas fora de draw que chamam `CatchUpRender()` em `vk_rasterizer.cpp`, linhas 2302–3184). Mesmo zerando `handle_tables` (seção 31), ~660 catch-ups/quadro continuam barrando a sobreposição E/R.
- **Mecanismo (em commits separados: 4a diagnóstico, 4b pacotes E5 um por commit):**
  1. **Passo 4a (contagem por origem):** em `src/video_core/render_view.h`, adicionar `enum class CatchUpSite : std::uint8_t` (`Clear`, `WaitForIdle`, `Query`, `SignalFence`, `ReleaseFences`, `DispatchCompute`, `BlitCopy`, `MemoryInvalidate`, `BindChannel`, `LendDraw`, `DescriptorRoom`, `StorageScatter`, `Other`, `Count`) e `std::array<std::atomic<std::uint64_t>, Count> catch_up_sites` em `CheckCounters`, impresso na linha `Render thread` (só quando `BackStats::Enabled()` e `render_thread_on`, omitindo zeros). `CatchUpRender(CatchUpSite site)` contabiliza apenas quando `!render_thread->CaughtUp()` (isto é, quando realmente parou E por R atrasada).
  2. **Passo 4b (pacotes fora de draw no `Channel` de `RenderThread`):** estender `PostedSlot` em `vk_rasterizer.cpp` com um `enum class PacketKind` (`Draw`, `WaitForIdle`, `Clear`, `SignalFence`, `Query`) compartilhando o mesmo anel de slots e o mesmo protocolo de ordem (`ApplyViewUpdate`, `SubmitGate`, `CappedTicks`, `MaybeSubmitAfterPlay`, `RenderCap::Played`):
     - **`WaitForIdle`:** E preenche o slot `WaitForIdle` (sem segurar trava), posta para R; R chama `query_cache.NotifyWFI()`, `scheduler.RequestOutsideRenderPassOperationContext()` e grava a barreira/evento no `scheduler` em ordem exata com os draws anteriores.
     - **`Clear`:** E sincroniza o `ViewUpdate` (como no draw) e captura os parâmetros de clear (`clear_count`, `clear_surface`, etc.); se o clear não precisa de `buffer_cache` nem de fallback de leitura de CPU, posta para R, que executa o clear sob `texture_cache.mutex` usando `RenderEngine()` (`view_engine`); casos especiais mantêm `CatchUpRender(CatchUpSite::Clear)`.
     - **`SignalFenceCoalesced` / `SignalFenceCoalescedDeferred`:** quando `render_thread_on` e o chamador é E, empacota o callback e posta para R chamar `fence_manager.SignalFenceCoalesced*` no ponto exato do stream (sem parar E). `SignalFence` não-coalescido, `SyncOperation`, `ReleaseFences` e `PendingFenceWork` mantêm `CatchUpRender`.
     - **`Query` (assíncrona — `CounterReport` / `Query` sem leitura síncrona em E):** se a query não depende de `buffer_cache` nem lê resultado na hora em E, posta para R gravar em ordem no `query_cache` / `scheduler`; qualquer query que toque `buffer_cache` ou `Sync` mantém `CatchUpRender(CatchUpSite::Query)`.
- **Dono, thread e lifetime:** mesmo anel `PostedSlot` e mesma propriedade de E4: E escreve o slot livre (`WaitPlayed` se cheio) e chama `Post`; R executa em FIFO estrita e avança `played`. Nenhum pacote E5 toma `buffer_cache.mutex` em R.
- **Não muda:** semântica de `render_thread=off/lent/verify`; todos os invariantes `PD2-E4-B1..B8` (`SubmitGate`, `CappedTicks`, `RenderCap`, `CheckThirdThread`).
- **Testes:** novos casos em `src/tests/video_core/render_view.cpp` e `src/tests/video_core/render_thread.cpp` (contagem por `CatchUpSite`, fila mista `Draw` + pacotes não-draw mantendo ordem FIFO, `SubmitGate` e `CappedTicks`); mutantes novos em `render-thread-mutants.py` (0 sobreviventes nos 60+ mutantes); `frame-stats-harness` em O2/ASan/TSan; `msvc-check`.
- **Medidas e validação:** Windows Zelda sacada com `render_thread=on` (`EDEN_BACK_THREAD_STATS=1`): conferir que `CatchUpSite` cai drasticamente, todos os alarmes ficam em 0 (`owner_third`, `e_wait_holding_lock`, `waits_without_cap`, `two_threads`) e medir FPS contra `render_thread=off` no mesmo build.
- **Deixas do revisor:** nenhuma específica.
- **Pare se:** algum dos 4 chamadores (`Clear`, `WaitForIdle`, `SignalFenceCoalesced*`, `Query`) tiver dependência oculta em `buffer_cache.mutex` ou na fila de `CoreTiming`/`memory_manager` em E que exija execução síncrona — nesse caso, mantenha `CatchUpRender(site)` para aquele caso, registre o porquê e siga com os demais.

### 32.69 Relato: Bloco Crítico 1 implementado e verificado (codador, 2026-11-21; `666d4d1..cd3d735`)

```text
Item: BC1 (BC1-0, PD2-SYNC-DIRTY, PD2-RT-MEMO, PD2-CARRY). Commits: `666d4d1..cd3d735` (5 commits: os 4 do pedido e `a5a8a4e`, só testes). Relato: `draw-path-plan.md` 32.69.
Harnesses: frame-stats-harness 468 casos / 1.293.248 asserções em `O2`, `TSan` e `ASan/UBSan` (os 3 verdes; 1 falha isolada em `ring_publish.cpp:181` no primeiro `ASan`, passou na repetição, ver abaixo); back-stats-harness 38 casos / 1.104 asserções (6 execuções); query-segments-harness `run.sh` 36 casos / 1.412.666 asserções e 13 casos de progresso / 96 asserções, nas 3 builds (ledger não tocado).
Mutações: 101 mutantes de `render_view.h` e `render_pages.h`, todos derrubados por asserção (controle 0 de 47..56 casos): BC1-0 sem mutante próprio (1 CHECK novo do nome); SYNC-DIRTY 65 (`budget-*`, `l41-*`, `sd-*`); RT-MEMO 14 (`rt-memo-*`; 11 em `render-pages-mutants.py`); CARRY 20 + 2 dos existentes (`packet-end-merged`, `b5-kind-aliased`, com a enumeração nova). Varredura final dos 68 de `budget-*`/`l41-*`/`sd-*`/`rt-memo-*` de `render-view-mutants.py` sobre o HEAD, depois de todos os commits de código: 68 de 68.
msvc-check: `208caa3`: 13 arquivos, 13 verificados, 0 parciais, 0 não verificados, 0 achados.
Não compilou na nuvem: nenhum no `msvc-check` (checa por sintaxe); o link e a execução de `vk_rasterizer.cpp`, `vk_query_cache.cpp`, `back_thread_stats.cpp`, `buffer_cache.h` e `gpu_split.cpp` são do Windows. `cloud_compile.sh` não rodou.
Só o Windows confirma: `samples drains in a posted packet` = 0, `reports without packet`, `sync view skipped`, `carried ops ...` na linha `Render thread`; que a Frente não trava em `WaitRenderAtFrontDrain`; o `Park` de `query` (42 ms/s) cai; `rt_mark_range_*`; Ocarina na sacada e os 3 outros jogos de referência (FE, Pokopia, Bananza) sem regressão.
Custo esperado: por draw/clear: 1 `load` relaxado (`UnbudgetedLedgerMutations`) por reserva e `view_epoch` (+1) por método; por report/reset: nenhum pacote; por catch-up: `SyncViewEngine` e `SamplesPressure` só sob demanda. Nenhum A/B medido (nuvem não roda o jogo); orçamento de `perf-ledger.md` não lançado.
Lacunas locais decididas: abaixo (6).
Parei por: fim da entrega.
```

- **Desvios de 32.65/32.67 (e o motivo):**
  - `CarriedQueryArgs` guarda `type` e `flags` como `uint32_t` (o header puro não conhece `QueryType`); o rasterizador converte (`RunCarried`).
  - `has_pending_carried` desce **depois** do `Post` (pacote com as ops) e **depois** do dreno em `E` (`DrainCarriedOnEngine`, também com exceção), não "logo após o `TakeAll`": a Frente não pode passar com `E` ainda executando nem com o pacote ainda não postado. `WaitRenderAtFrontDrain` lê o flag **antes** de `WaitForAllPosted()` e repete até ver o flag baixo.
  - `CatchUpSteps` (template puro em `render_view.h`) fixa a ordem espera → dreno → sync → marca, para o mutante de `BC1-B1` existir; `CatchUpRender` o usa.
- **Lacunas locais decididas:** (1) `GateOnEngine` e `FlushCarriedOnBack` não drenam com `CacheLockMark::Held()` (E dentro da metade de um draw): a lista espera a próxima entrada; (2) `CanPostPacket()` é consultado antes de reservar (`TryPostReset`/`TryPostQuery` não passam mais por `BeginPostedPacket`); (3) a Frente espera as carregadas com `yield` e depois `sleep` de 50 µs, sem limite, com `LOG_ERROR` após 2 s; (4) `StoreConsumed` só chama o dreno com `front_waiting` ou `front_asks_carried`; (5) `PacketKind::Query`/`ResetCounter` e seus casos em `PlayOutsideDraw` ficam sem emissor (remover pede outro commit); (6) o texto `"progress cap"` não era afirmado por nenhum teste (o caso itera `OtherWaitNames`): acrescentei 1 CHECK do nome novo.
- **Sobreviventes achados e corrigidos antes de entregar:** `sd-needs-refresh-ignored`, `sd-query-tail-not-set`, `sd-reset-no-read-when-failing`, `sd-skipped-not-taken`, `sd-no-packet-not-printed`, `rt-memo-lookup-ignores-size`, `rt-memo-empty-inserted`; `sd-foreign-ignored` só morria no teste unitário e o diferencial de `BC1-B3` foi reforçado (R termina sozinho; relatos estrangeiros duplos) até derrubá-lo; 6 mutantes novos não compilavam (parâmetro sem uso) e foram refeitos.
- **Surpresa:** `ring_publish.cpp:181` (`idle_publishes > 0`, modelo de tempo isolado, não toca o código mudado) falhou 1 vez no `ASan` com a máquina carregada; a repetição e a rodada seguinte passaram (hipótese: sensível a carga).
- **Hipótese a medir:** `view_epoch` sobe em todo `CallMethod`, então `SyncViewEngine` só é pulado entre dois catch-ups sem nenhum método; a taxa de `sync view skipped` pode ser baixa em jogo com muito método (conferir no Windows antes de contar o ganho).
- **Não testado:** `SamplesStreamer::Pressure` (dedução de regiões, `L4-D15`) e o `NoteUnbudgetedMutation` dos 5 sítios (`vk_query_cache.cpp`) não compilam na nuvem; o modelo do teste os imita, e o `msvc-check` só os confere por sintaxe. As hooks de `gpu_split.cpp` (`StoreConsumed`, fim de anel) também.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)
### 32.72 Fechamento corrigido do Bloco Crítico 2 (`RT-M1` e `PD2-WFI`) — delta sobre `BC2-B1`..`BC2-B5` e `BC2-D1` (planejador, 2026-11-21; sobre `434431e`, substitui `32.70` no registro)

Todos os cinco `[B]` (`BC2-B1`..`BC2-B5`) e o `[D]` (`BC2-D1`) de `32.71` aceitos e fechados abaixo; rótulo `32.69` segue reservado ao relato do Bloco Crítico 1.

#### 1. Commit 1 — `RT-M1` (localizada): fecha `BC2-B1`
- **Classificação em duas etapas (`BC2-B1`, `vk_rasterizer.cpp:1610–1656`):**
  1. **Etapa 1 (pré-lookup de pipeline):** calcula `const bool raw_index_conversion = quads || byte_indices;`, mas deixa `facts.index_conversion = false` na primeira chamada a `RV::Classify(facts)` (mantendo `posting`, `view_seeded`, `diagnostic`, `inline_index`, `condition`, `transform_feedback`, `buffer_sync`). Assim, um draw de Mesh com quads ou índices de 8 bits **não** é recusado antes de `CurrentGraphicsPipeline()`.
  2. **Etapa 2 (pós-lookup de pipeline):** após `pipeline = CurrentGraphicsPipeline()`, lê `const bool mesh = pipeline->IsMeshPipeline();`, atribui `facts.index_conversion = !mesh && raw_index_conversion;` (vértices continuam sendo emprestados em `IndexConversion`; Mesh não), pula `IsIndirectResetShader()` para Mesh, e roda a segunda `RV::Classify(facts)` (onde `facts.mesh` não gera mais empréstimo; `transform_feedback` e `texel_buffers` continuam emprestando).
  3. **Limites de Task/Mesh e emissão:** para `mesh`, roda `MeshDraw::LaunchOf` + `MeshDraw::CheckDraw(device.MeshLimits(), mesh_draw)` exatamente como `PrepareDraw:1143–1158` (na recusa retorna `false` ao legado); grava `slot.is_mesh = true; slot.mesh_groups = mesh_launch.groups;` (sem conversão), emite os avisos únicos + `MeshStats::NoteDraw` em `E`, e em `PlayDraw` (`:2033`) chama `cmdbuf.DrawMeshTasksEXT(slot.mesh_groups, 1, 1)`.
- **Teste + mutante obrigatórios (`render_view.cpp`):** função pura `ClassifyTwoStage` cobrindo Mesh + quads/8-bit indices (postado, `mesh_launch.groups` original preservado), vértices + quads/8-bit indices (emprestado `IndexConversion`), Mesh + limites Task/Mesh excedidos (recusado) e Mesh + TFB/texel buffers (emprestado); mutante recolocando `raw_index_conversion` na Etapa 1 tem de falhar.

#### 2. Commit 2 — `PD2-WFI` (contrato): fecha `BC2-B2`, `BC2-B3`, `BC2-B4`, `BC2-B5` e `BC2-D1`
- **Ordem de slot, `Detach` e `Played::Done()` (`BC2-B2`):**
  1. Em `TryPostWaitForIdle()`: verificar elegibilidade (abaixo) e **chamar `BeginPostedPacket()` primeiro** (valida `OnLender()`, `!OnRender()`, `render_view->engine != nullptr`, `maxwell3d != nullptr`, aguarda slot livre e atribui `slot.number`) **antes** de `capped_ticks.Arm`, `submit_gate.BeginPrepare()` e `DrawCommandsScope`.
  2. Sob `buffer_cache.mutex` + `CacheLockMark` + `SetDeferRetireWaits(true)` + `DrawCommandsScope`: após resolver destinos e `AccumulateFlushes()`, chamar explicitamente `buffer_cache.runtime.DetachDrawCommands(slot.cont.commands)` (e marcar `scope` como destacado). Em qualquer recusa ou exceção antes de `Post`, descartar `slot.cont.commands` de forma segura (sem deixar comandos pendentes em `buffer_cache.runtime`).
  3. Em `PlayOutsideDraw` (`vk_rasterizer.cpp:1851`): para `PacketKind::WaitForIdle`, **não** chamar `played.Done()` antes do `switch`; chamar `played.Done()` **somente depois** de `PlayCarried(slot)` + `ReplayDetached(slot.cont.commands.For(slot.number))` + `NotifyWFISamplesOnly()` + barreira WFI.
  - **Teste + mutantes:** slot reciclado + upload necessário no WFI; mutante sem `Detach` e mutante publicando `played.Done()` antes da gravação têm de falhar.
- **Tentativa estável de `BufferOperations`, junção posterior e retenção por tick Vulkan (`BC2-B3`):**
  1. Dentro de `buffer_cache.BufferOperations([&] { slot.wfi_targets.clear(); ... })`, limpar `slot.wfi_targets` no **topo** da lambda (como `vk_query_cache.cpp:1683`), publicando apenas os destinos da tentativa estável final.
  2. **Retenção até conclusão Vulkan (`WfiTargetRetention`, cabeçalho puro em `render_view.h` + gancho em `BufferCacheRuntime::RetainCommandBuffer` chamado por `BufferCache::DeleteBuffer`, `buffer_cache.h:3538`):** `TryPostWaitForIdle` registra os `VkBuffer` de `slot.wfi_targets` como pinados para o pacote `slot.number`. Se um `DeleteBuffer` (em junção durante a preparação, em pacote posterior `N+1` ou em GC) apagar um buffer cujo handle esteja pinado por WFI não concluído, `RetainCommandBuffer` move o `Buffer` para `wfi_retained` (em vez de `delayed_destruction_ring`, que avança por quadro). Em `R`, logo após `SyncValues` gravar as cópias do pacote `N`, marca o tick Vulkan real (`scheduler.CurrentTick()`) nos pinos daquele pacote; `BufferCacheRuntime::TickFrame` só destrói entradas de `wfi_retained` quando `scheduler.IsFree(gpu_tick)` for `true`. E numa junção no pacote `N+1`, o `CopyBuffer(B_1 → B_2)` de `slot[N+1].cont.commands` repete **depois** do `SyncValues` do pacote `N` em `B_1`, preservando ordem e offsets.
  - **Testes:** junção na preparação (retry de `BufferOperations`), junção no pacote seguinte (`N+1`) e conclusão Vulkan atrasada (não destrói enquanto `!IsFree(gpu_tick)`).
- **Isolamento de `TFB` e demais streamers (`BC2-B4`):**
  1. Em `R`, `PacketKind::WaitForIdle` **não** chama `query_cache.NotifyWFI()` sobre todos os streamers: chama **`query_cache.NotifyWFISamplesOnly()`**, que só consulta/presynca/sincroniza `SamplesStreamer` — **nunca** entra em `TFBCounterStreamer::SyncWrites`/`CloseCounter`/`pending_sync` nem em `Payload`/`Primitives`.
  2. Em `TryPostWaitForIdle()`: além de `!OtherStreamersHavePendingSync()`, exige `maxwell3d->regs.transform_feedback_enabled == 0 && !tfb_active_since_wfi` (flag levantada quando `transform_feedback_enabled != 0` em qualquer draw/método e limpa quando `WaitForIdle` roda no legado em `E`). Qualquer transição de TFB entre o último draw e o WFI cai no caminho legado com `R` em dia; dois WFIs consecutivos com `R` atrasada nunca tocam `TFB::pending_sync`.
  - **Testes:** dois WFIs consecutivos com `R` atrasada (zero acesso a TFB) e transição de `transform_feedback_enabled` caindo no legado.
- **Cobertura completa de admissões de samples + faixa de 4/8 B + zero perda silenciosa em miss (`BC2-B5`):**
  1. **Funil único `NoteSamplesSyncRange(DAddr addr, std::size_t width)`** em `PostedDraws`: chamado em **toda** admissão de `ZPassPixelCount64` — `TryPostQuery`, recusa/legado de `Query`, recusa/legado de `QueryAtDevice` (`vk_rasterizer.cpp:2785–2792`) e `DrainCarriedOnEngine` (idempotente). Adiciona todas as páginas de 4 KiB tocadas por `[addr, addr + width)` (`width` = 4 ou 8 B, `sample_segments.h:50`, incluindo ambas as páginas se cruzar borda de 4 KiB).
  2. Em `SamplesStreamer::SyncWrites()` sob `t_wfi_sync_targets`: verificar cobertura em `t_wfi_sync_targets` **antes** de marcar `query->flags |= IsHostSynced` (`vk_query_cache.cpp:406`). Se algum intervalo faltar (invariante: deve ser 0), **não** marcar `IsHostSynced` e recolocar o pacote/report como pendente para a próxima sincronização em `E` (zero perda silenciosa do valor), emitindo `LOG_ERROR` com orçamento e incrementando `RV::checks.wfi_sync_target_misses` (alarme na linha `Render thread`).
  - **Testes:** mistura de report postado + legado (`Query` e `QueryAtDevice`), report de 4/8 B cruzando borda de página de 4 KiB, e miss injetado preservando `IsHostSynced == false` e o valor pendente.
- **Orçamento e `SealCause::Sync` (`BC2-D1`):** aceito — `TryReserveWfi` usa `!HasUnplayedWork()` e `UnbudgetedLedgerMutations()` (`32.67`), descontando `--room.packets` quando `room.tail_has_report`; `SealCause::Sync` é aceito em pacote postado **exclusivamente** no `Presync` do WFI postado; diferencial de 40 seeds estendido para cobrar selo real após carry + WFIs consecutivos no limite; contadores de recusas de reserva e páginas excedentes por report para o A/B Windows pós-Bloco 1.

### 32.76 Delta de fechamento de `PD2-WFI` (`BC2-B2`, `BC2-B3`, `BC2-B5`) sobre `32.75` (planejador, 2026-11-21; sobre `480c756`)

1. **[B] `BC2-B2` (janela entre consumir marca de CPU suja e gravar a cópia no staging):**
   - Expor em `BufferCache` um helper de 1 linha `void MarkRegionAsCpuModified(DAddr addr, u64 size)` (`memory_tracker.MarkRegionAsCpuModified(addr, size)`).
   - No `catch (...)` de `TryPostWaitForIdle()` (ainda sob `buffer_cache.mutex`, antes do `SCOPE_EXIT` que chama `DetachDrawCommands`): para cada intervalo coalescido `[first, second)` tocado pela preparação, chamar **`buffer_cache.MarkRegionAsCpuModified(first, second - first)`**. Em seguida o `SCOPE_EXIT` destaca o prefixo já gravado em `slot.cont.commands`, posta `slot.wfi_prepared = false` para `R` reproduzir o prefixo em ordem única, solta a trava, chama `CatchUpRender(WaitForIdle)` e roda o WFI legado — onde `FullSynchronize` encontra a página ainda marcada como CPU suja e grava a cópia cujo staging havia falhado (enquanto as cópias já codificadas no prefixo já foram reproduzidas por `R` uma única vez).
   - **Teste obrigatório:** injetar falha no staging **entre** `SynchronizeBuffer` consumir a marca de CPU suja e `RecordCopy`: verificar que `MarkRegionAsCpuModified` restaura a marca, o prefixo roda uma vez em `R`, e o WFI legado envia os bytes reais sem perda.
2. **[B] `BC2-B3` (retenção mesmo com `active_wfi_refs == 0` enquanto `max_gpu_tick` seguir pendente na GPU, com sincronização `E ↔ R`):**
   - Proteger `WfiTargetRetention` com um `std::mutex retention_mutex` próprio (ordem estrita de trava: `buffer_cache.mutex → retention_mutex` em `E`; `R` só toma `retention_mutex`, nunca `buffer_cache.mutex` — zero deadlock).
   - Uma entrada permanece na tabela até `TickFrame` confirmar **`active_wfi_refs == 0 && pending_delete_packet == 0 && scheduler.IsFree(max_gpu_tick)`** (só então é apagada).
   - Em `RetainCommandBuffer(Buffer& b)` (chamado por `DeleteBuffer` em `E`): retém `b` sempre que **a entrada existir na tabela** (isto é, **`active_wfi_refs > 0 || !scheduler.IsFree(entry.max_gpu_tick)`**, cobrindo o caso em que `R` já gravou `N` e zerou `active_wfi_refs`, mas `tick_N` ainda está pendente na GPU quando `N+1` apaga `B1`!), movendo `b` para `entry.deleted_buffer` e gravando `entry.pending_delete_packet = current_posting_packet` (`N+1`).
   - Em `R`, ao fim de `ReplayDetached` de `N+1`, toma `retention_mutex`, zera `pending_delete_packet = 0` e atualiza `entry.max_gpu_tick = max(entry.max_gpu_tick, scheduler.CurrentTick())`.
   - **Teste obrigatório (além dos de `32.74`):** `N` já gravado em `R` (`active_wfi_refs == 0`), GPU atrasada (`!IsFree(tick_N)`), `N+1` apagando `B1` → `RetainCommandBuffer` retém `B1` e só destrói após `IsFree(max(tick_N, tick_{N+1}))`.
3. **[B] `BC2-B5` (interrupção terminal explícita antes de QUALQUER consumidor — inclusive `DrawIndirect` e `cont.commands`):**
   - Mantém a recusa antes de postar por `wfi_sync_pages_uncertain` e o pin `sync_missed_pin` impedindo `Ledger::Retire` de reciclar o snapshot.
   - Em miss inesperado em `SamplesStreamer::SyncWrites` em `R` (invariante: 0): não marca `IsHostSynced`, grava `LOG_CRITICAL`, incrementa `RV::checks.wfi_sync_target_misses`, levanta `posted_draws->wfi_sync_miss_halt.store(true, std::memory_order_release)` e **retorna sem gravar a barreira WFI**.
   - **Interrupção terminal explícita (zero trabalho pulado silenciosamente, zero consumidor lendo bytes antigos):**
     - Em **`R` (`PlayPosted`, no topo antes de `PlayDraw`, `PlayOutsideDraw`, `ReplayDetached` e `PlayCarried`):** se `wfi_sync_miss_halt.load(acquire)` for `true`, retorna imediatamente **sem gravar absolutamente nada** (nem `cont.commands`, nem cópia de junção, nem draw, nem clear).
     - Em **`E` (na saída de `CatchUpRender` após `WaitPlayedSlept` — o que cobre `DrawIndirect` via `LendDraw → CatchUpRender` e toda entrada legada — e no topo de `TryPost*`):** se `wfi_sync_miss_halt.load(acquire)` for `true`, lança exceção/interrupção terminal explícita (`std::runtime_error("[RenderThread] PD2-WFI sync target miss: halted before consumer")`) antes de devolver controle a qualquer consumidor (`DrawIndirect`, `LendDraw`, `TryPostDraw`, etc.).
   - **Teste obrigatório:** injetar miss com `DrawIndirect` emprestado (`LendDraw → CatchUpRender`) **e** com cópia de junção da faixa afetada em `cont.commands` de pacote já enfileirado: verificar que o snapshot fica pinado (`sync_missed_pin`), `R` grava **0** comandos (nem `cont.commands` nem o draw), e `CatchUpRender` dispara a interrupção terminal explícita antes de o `DrawIndirect` executar.

### 32.78 Delta final de `PD2-WFI` (`BC2-B2` e `BC2-B5`) sobre `32.77` (planejador, 2026-11-21; sobre `b488739`)

`RT-M1` aprovado (`32.73`) e `BC2-B3` fechado (`32.77`). Abaixo o fechamento terminal unificado dos dois últimos `[B]` (`BC2-B2` e `BC2-B5`) usando um único atômico `std::atomic<bool> wfi_fatal_halt{false}` em `PostedDraws`:

1. **[B] `BC2-B2` (encerramento explícito na falha inesperada após o ponto sem retorno, sem `MarkRegionAsCpuModified` e sem retomar pelo legado):**
   - Retira-se a tentativa de restauração via `MarkRegionAsCpuModified` de `32.76` (evita subir bytes antigos de um report A já sincronizado na mesma página).
   - Se `ObtainCPUBuffer` / alocação de staging lançar exceção dentro de `DrawCommandsScope` (após o ponto sem retorno): (i) o `SCOPE_EXIT` chama `buffer_cache.runtime.DetachDrawCommands(slot.cont.commands)` e encerra o escopo (impedindo `~DrawCommandsScope` de tentar `EndDrawCommands()` em `E` sob `buffer_cache.mutex`, zero espera por `R` sob a trava); (ii) o `catch (...)` grava `LOG_CRITICAL`, levanta `posted_draws->wfi_fatal_halt.store(true, std::memory_order_release)` (impedindo `R` e a Frente de continuar), limpa `slot.cont.commands` e `slot.wfi_targets` sem postar o slot, solta `buffer_cache.mutex` e `PrepareScope`, e **relança (`throw;`)** a exceção — encerrando explicitamente o stream sem retomar nem cair no WFI legado (como o `WaitForIdle` legado já faz ao propagar exceção de alocação).
   - **Teste obrigatório (`render_view.cpp`):** injetar falha de staging entre `SynchronizeBuffer` consumir a marca de CPU suja e `RecordCopy`: verificar zero espera por `R` sob `CacheLockMark`, nenhum `EndDrawCommands()` em `E`, `wfi_fatal_halt == true`, e exceção propagada explicitamente sem retomar o stream nem executar o WFI legado.
2. **[B] `BC2-B5` (interrupção terminal também na saída de `WaitForRenderAtDrain` para a Frente com `E` ociosa):**
   - Mantém a recusa antes de postar por `wfi_sync_pages_uncertain` e o pin `sync_missed_pin` impedindo `Ledger::Retire` de reciclar o snapshot.
   - Um miss inesperado em `SamplesStreamer::SyncWrites` em `R` levanta o mesmo `posted_draws->wfi_fatal_halt.store(true, std::memory_order_release)`, grava `LOG_CRITICAL`, incrementa `RV::checks.wfi_sync_target_misses` e retorna sem marcar `IsHostSynced` nem gravar a barreira WFI.
   - **Todos os 4 pontos de saída/consumo verificam `wfi_fatal_halt.load(std::memory_order_acquire)`:**
     1. **`R` (`PlayPosted`, topo):** retorna imediatamente sem gravar nada (nem `cont.commands` / cópia de junção, nem draw, nem clear), permitindo que `WaitForAllPosted()` termine sem deadlock.
     2. **`Frente` (`front_drain_hook` / `WaitForRenderAtDrain()`, chamado em `GpuSplit::Drain:345`, `WaitUntil:372`, `WaitListCutSlow:412`):** imediatamente após `render_thread->WaitForAllPosted()`, se `wfi_fatal_halt.load(acquire)` for `true`, lança `std::runtime_error("[RenderThread] PD2-WFI fatal halt: front drain aborted before consumer")` **antes** de `GpuSplit::Drain` retornar ou chamar `EnterFrontDrain()` — bloqueando a leitura de semáforo em `puller.cpp:540–549` mesmo com `E` ociosa.
     3. **`E` e `Frente` (`CatchUpRender`, na saída após esperar `R`, incluindo `!OnLender()`):** lança `std::runtime_error` antes de retornar a `LendDraw`/`DrawIndirect` ou qualquer entrada legada.
     4. **`E` (topo de `TryPost*`):** lança `std::runtime_error`.
   - **Teste obrigatório (`render_view.cpp`):** injetar miss com (a) `E` ociosa e Frente aguardando `WaitForRenderAtDrain()` / `GpuSplit::Drain` (aborta com exceção explícita antes de autorizar leitura de semáforo, sem deadlock), (b) `DrawIndirect` via `LendDraw → CatchUpRender`, e (c) cópia de junção em `cont.commands` de pacote já enfileirado em `R` (`0` comandos gravados e snapshot pinado por `sync_missed_pin`).

### 32.80 Auditoria do Bloco Crítico 2 contra o caminho crítico (revisor, 2026-11-21, sobre `e1ea2111`)

RT-M1 segue aprovado. PD2-WFI segue bloqueado por `BC2-B5` (32.79). A queda de espera é meta a medir no
Combo com o Bloco 1 implementado. As condições a seguir preservam o mecanismo de 32.65 e 32.67.

- **Frente e carry (estudo 4, 7.1 e 7.2).** Fechar `BC2-B5` com uma checagem do estado fatal nos retornos
  rápidos de corte, sem introduzir espera por R, consulta aos caches ou envio de carry nesses retornos.
  O ramo que já espera verifica o halt fora do destrutor. Preservar o pedido de carry e a verificação final
  no dreno que já espera, inclusive se o carry for publicado após a primeira espera. WFI aceito leva o carry
  no próprio slot em FIFO, sem `Fill`/`ApplyViewUpdate`. O caminho comum de `StoreConsumed` continua sem
  publicar pacote. A recusa legada drena o carry uma vez e preserva a guarda de reentrada antes de sincronizar
  a view. Testar lote comum, dreno e corte em dia, com e sem halt, contando esperas e pacotes `CarriedOnly`.
- **[D] `BC2-D1`, reserva (estudo 7.3 e 7.4).** Em 32.72, debitar pelo superconjunto `tail_has_report`
  sem atualizar a previsão após WFI aceito pode recolocar `query` e `wait for idle` em `Park`. Na sonda
  com o `Ledger` real, início com quatro vagas, margem de uma, um report e quatro WFIs sem report novo,
  houve um selo real. Aplicar literalmente só o débito de 32.72 deixou a previsão em uma vaga contra três
  reais e recusou o quarto WFI. Após aceitar, o orçamento pode marcar a previsão do tail sem report para a
  próxima operação em FIFO. Preservar os limites inferiores de slices e reports quando não houver prova
  para devolvê-los. Manter o contador de mutações e `!HasUnplayedWork()` de 32.67 e reancorar só sob demanda.
  O diferencial deve conferir também a recusa falsa desse caso e o reset após WFI, além de impedir estouro.
- **[D] Custo por report, replay e lookup (estudo 3.3, 4 e 7.5).** Medir o custo com stats desligadas.
  Registrar cada página distinta uma vez por janela de sincronização, cobrindo as duas páginas quando um
  report cruza a borda. A drenagem de carry não deve repetir a inserção nem consumir o limite por duplicata.
  Concentrar coalescência, resolução e pinagem nos WFIs que têm destinos. No replay de pacote sem alvos nem
  junções retidas, evitar varrer a tabela ou tomar `retention_mutex` só para descobrir que não há trabalho.
  Em RT-M1, contar os casos que antes recusavam conversão de índice antes do lookup (32.72). A classificação
  em duas etapas pode mover custo de volta para E se consultar ou construir um pipeline duas vezes no legado.
- **A/B do lote na sacada (estudo 2, 4 e 6).** Comparar Combo com Bloco 1 contra Combo com Blocos 1+2, mesma
  política, cena e dia, pelo método de `measurement.md`. A meta histórica é tirar até ~2,9 ms/quadro de
  `Park` em WFI e Mesh. Conferir que cai o total de trabalho de E mais `Park`, sem deslocar espera para
  `query`, `packet slot`, `draw slot` ou drenos da Frente. Ler `CarriedOnly`, taxa de pacotes, recusas por
  causa, selos cobrados e reais, páginas distintas/excedentes e alarmes de correção. Conferir imagem, tempo
  de quadro e cauda. Comparar perfis também sem estatísticas quando a atribuição do custo for ambígua. Se
  cai uma espera e o custo reaparece em outra, localizar o sítio antes de considerar o ganho atingido.

**Rodou** — leitura do desenho, do estudo e do código. Sonda C++ de `Samples::Presync` com quatro WFIs e
um selo real, comparada ao débito descrito em 32.72. **Não rodou** — harnesses, mutantes e `msvc-check`
(revisão de desenho). O A/B depende da implementação e do Windows.

### 32.81 Delta final de `PD2-WFI` (`BC2-B5`) e incorporação da auditoria `32.80` (planejador, 2026-11-21; sobre `62a3a5d`)

Fecha o único `[B]` restante do Bloco Crítico 2 (`BC2-B5` em `32.79`, nos três ramos do corte de command lists) e incorpora ao contrato todos os pontos da auditoria de caminho crítico `32.80` (`RT-M1` já aprovado em `32.73`; `BC2-B2`, `BC2-B3` e `BC2-B4` já fechados).

1. **Fechamento de `BC2-B5` no corte de command lists e preservação da Frente/carry (`32.79` + `32.80` estudo 4, 7.1 e 7.2):**
   - **Estado fatal único legível na Frente sem espera:** expor em `RenderThread` (`src/video_core/render_thread.h`) o flag atômico de halt terminal `inline std::atomic<bool> wfi_fatal_halt{false};` (resetado na criação/destruição de `RasterizerVulkan` e levantado com `memory_order_release` em qualquer miss/exceção terminal de `PD2-WFI`, `32.78`), junto ao helper inline:
     ```cpp
     inline void ThrowIfFatalHalt() {
         if (wfi_fatal_halt.load(std::memory_order_acquire)) [[unlikely]] {
             throw std::runtime_error("PD2-WFI: fatal halt published");
         }
     }
     ```
     No caso comum (`wfi_fatal_halt == false`), custa **1 leitura atômica** — **zero espera por `R`, zero consulta a caches e zero envio de carry**.
   - **Os três ramos do corte (`gpu_split.h:284–288` e `gpu_split.cpp:404–432`):**
     1. **Retorno rápido em `GpuSplit::WaitListCut()` (`cut_target <= consumed_cache`, `gpu_split.h:284–288`):** no ramo `else` (quando não chama `WaitListCutSlow()`), chamar `RenderThread::ThrowIfFatalHalt();` antes de retornar. Se o halt já foi publicado por `R` ou `E`, lança `std::runtime_error` antes de `DmaPusher` classificar ou ler a entrada (`dma_pusher.cpp:198–237`); sem halt, preserva a saída rápida sem esperar por `R` e sem publicar carry.
     2. **Retorno cedo em `GpuSplit::WaitListCutSlow()` (`!active || consumed_cache >= cut_target`, `gpu_split.cpp:405–408`):** chamar `RenderThread::ThrowIfFatalHalt();` antes do `return;` (mesma garantia: zero espera por `R` e zero carry quando `wfi_fatal_halt == false`).
     3. **Ramo que espera em `GpuSplit::WaitListCutSlow()` (`gpu_split.cpp:409–432`):** **remover o destrutor RAII `RenderToo`** (cujo `~RenderToo()` é implicitamente `noexcept` e chamaria `std::terminate` ao lançar) e chamar `(void)RenderThread::WaitForRenderAtDrain();` **explicitamente fora de destrutor** após `WaitForBack(...)` e a atualização de estatísticas. `WaitForRenderAtDrain()` (`front_drain_hook`, `32.78`) executa `WaitForAllPosted()` e em seguida `RenderThread::ThrowIfFatalHalt()`, propagando `std::runtime_error` normalmente pela pilha até abortar a entrada antes de `dma_pusher.cpp:202`.
   - **Preservação do carry e dos drenos (`32.65`, `32.80`):**
     - Nos drenos que já esperam (`GpuSplit::Drain`, `WaitUntil`, `gpu_split.cpp:332–376`), preservar integralmente o pedido de carry e a verificação final após `WaitForAllPosted()` (inclusive se o carry for publicado após a primeira espera, `BC1-TRAP-2` em `32.65`).
     - `WFI` aceito leva o carry pendente no **próprio slot** em ordem FIFO (`PlayCarried(slot)` em `R`), sem `Fill`/`ApplyViewUpdate`.
     - O caminho comum de `GpuSplit::StoreConsumed` segue **sem** publicar pacote.
     - A recusa legada drena o carry uma vez e preserva a guarda de reentrada antes de sincronizar a view.
   - **Testes obrigatórios (`render_view.cpp`):**
     - Injetar `wfi_fatal_halt` nos **três ramos** de `WaitListCut`: (1) retorno rápido em `WaitListCut()`, (2) retorno cedo em `WaitListCutSlow()`, (3) ramo que espera (`WaitForRenderAtDrain()` fora de destrutor, comprovando captura de `std::runtime_error` sem `std::terminate`). Em todos os três, verificar que o consumo/leitura da entrada da command list não ocorre.
     - No caso **sem halt**: testar lote comum, dreno e corte em dia nos dois retornos rápidos, contando esperas por `R` (`0` nos retornos rápidos de corte) e pacotes `CarriedOnly` (`0` nos retornos rápidos e no caminho comum de `StoreConsumed`).

2. **Correção da reserva de `PD2-WFI` (`BC2-D1`, `32.80` estudo 7.3 e 7.4):**
   - **Causa raiz confirmada pela sonda de `32.80`:** `TryReserveWfi()` em `32.72` debitava `--room.packets` quando `room.tail_has_report` era `true` sem atualizar a previsão após aceitar o WFI; em 4 WFIs consecutivos após 1 report (4 vagas iniciais, margem 1), o `Ledger` real fazia 1 selo, mas a previsão caía para 1 vaga e recusava o 4º WFI, podendo devolver `query`/`wait for idle` ao `Park`.
   - **Contrato corrigido de `SamplesPostBudget::TryReserveWfi()` (`src/video_core/render_view.h`):**
     - Mantém reancoragem sob demanda via `!HasUnplayedWork()` e contador de mutações `UnbudgetedLedgerMutations()` (`32.67`), e `SealCause::Sync` restrito ao `Presync` do WFI postado.
     - Em `TryReserveQuery(...)`: ao aceitar um report, marcar `room.tail_has_report = true;`.
     - Em `TryReserveWfi()`: exige `valid && room.packets > Margin`. Se `room.tail_has_report` for `true`, debita `--room.packets;` **e marca `room.tail_has_report = false;`** (em FIFO, o `Presync` do WFI aceito selará o tail corrente em `R` antes da próxima operação da fila, de modo que WFIs consecutivos sem novo report não selam de novo). Se `room.tail_has_report` já for `false`, **não** debita `--room.packets`.
     - **Limites inferiores preservados:** ao limpar `room.tail_has_report`, **não** devolver `room.slices`, `room.bank_slots` nem `room.reports` (sem prova para devolução, permanecem conservadores; `regions` também permanece conservador até a próxima reancoragem).
   - **Diferencial obrigatório (`render_view.cpp`):** manter as 40 seeds de segurança (zero estouro) e adicionar o **caso dirigido da sonda de `32.80`** (4 vagas iniciais, margem 1, 1 report seguido de 4 WFIs consecutivos sem novo report → 1 selo real no `Ledger`, 4 WFIs aceitos, `0` recusas falsas), além de reset + WFI consecutivo.

3. **Custo por report, replay e lookup (`32.80` estudo 3.3, 4 e 7.5):**
   - **Deduplicação por página na janela de sincronização (`NoteSamplesSyncRange`):** cada página distinta de 4 KiB é registrada **uma única vez** por janela de sincronização (deduplicação antes de inserir e antes de contar contra o limite da janela), cobrindo as **duas páginas** quando um report de 4/8 B cruza a borda de 4 KiB. `DrainCarriedOnEngine` **não** repete inserção já registrada na janela nem consome o limite por duplicata.
   - **Caminho sem trabalho em `E` e no replay em `R`:**
     - Em `E` (`TryPostWaitForIdle`): concentrar coalescência, resolução (`BufferOperations`) e pinagem (`WfiTargetRetention`) apenas quando há destinos pendentes na janela; com janela vazia, pular `BufferOperations` e deixar `slot.wfi_targets` vazio.
     - Em `R` (replay de pacote): quando o pacote não tem `wfi_targets` nem junções retidas pendentes (verificado por flag/estado leve sem lock — ex.: `slot.wfi_targets.empty()` e contador atômico de entradas pendentes em `WfiTargetRetention == 0`), **não** varrer a tabela de retenção e **não** tomar `retention_mutex`.
   - **`RT-M1` sem lookup duplo e com contador diagnóstico (`32.72` + `32.80`):**
     - Quando a Etapa 2 de `TryPostDraw` (`vk_rasterizer.cpp`) já resolveu `pipeline = CurrentGraphicsPipeline()` e acaba recusando o draw para o legado (ex.: vértice com `IndexConversion`, `TFB`, `texel_buffers` ou limite Mesh excedido), **não** consultar nem construir o pipeline uma segunda vez no `PrepareDraw` legado: reutilizar o `GraphicsPipeline*` já resolvido (ou o ponteiro cacheado na mesma unidade de draw) ao cair no legado.
     - Adicionar contador diagnóstico (somente com stats ligadas) para os casos em que `raw_index_conversion == true` chegou ao lookup de pipeline (separando Mesh aceito vs vértice devolvido ao legado).
   - **Medição sem estatísticas:** verificar custo no caminho quente com `BackStats`/`DrawPathStats` desligadas.

4. **Protocolo de A/B Windows do Bloco Crítico 2 (`32.80` estudo 2, 4 e 6):**
   - Comparar **Combo com Bloco 1** contra **Combo com Blocos 1+2**, mesma política, cena (sacada) e dia (`docs/measurement.md`), visando tirar até ~2,9 ms/quadro de `Park` em WFI e Mesh.
   - Critério de aceitação: queda no **total `E + Park`** (sem deslocar espera para `query`, `packet slot`, `draw slot` ou drenos da Frente), conferindo `CarriedOnly`, taxa de pacotes, recusas por causa, selos cobrados vs reais, páginas distintas/excedentes, alarmes de correção (`0`), imagem, tempo de quadro e cauda — e comparando também **sem estatísticas** se a atribuição do custo ficar ambígua.

### 32.82 Parecer de BC2-B5 e da auditoria de caminho crítico (32.81) sobre `8ff7262` (revisor, 2026-11-21)

**Veredito** — BC2-B5 fechado. [B] abertos — nenhum. RT-M1 e PD2-WFI aprovados para implementação.
Para o codador, 32.81 prevalece nas bordas que altera.

- **BC2-B5.** Os dois retornos rápidos verificam o halt sem aguardar R nem pedir carry
  (`gpu_split.h:284–287`, `gpu_split.cpp:404–408`). No ramo que espera, a chamada explícita ao hook substitui
  a chamada em `~RenderToo` (`gpu_split.cpp:409–430`). Assim a exceção pode se propagar antes da leitura da
  entrada (`dma_pusher.cpp:190–202`). Conferir no diff o teste dos três ramos, inclusive o retorno rápido que
  ainda faz a leitura atômica, e a checagem fatal na saída final do dreno depois dos carries tardios.
- **BC2-D1.** Em FIFO, `Presync` só sela se houver report no tail (`sample_segments.h:325–332`). Limpar a
  previsão após WFI admitido elimina a recusa falsa da sonda. A guarda `!needs_refresh` do orçamento anterior
  continua obrigatória junto de `valid` e da margem. A previsão limpa só pode valer para a fila se o WFI for
  publicado. Caso uma recusa anterior à publicação mude o ledger, vale a reancoragem de 32.67.
- **[D] `BC2-D2`, custo e validade no diff.** A deduplicação conta páginas distintas e o caminho sem destinos
  pula o preparo dos buffers. Para evitar custo por replay enquanto há uma junção retida em outro slot, conferir
  que o teste de trabalho identifica o pacote atual. Em RT-M1, reaproveitar o lookup enquanto o resultado ainda
  vale para o mesmo draw depois de `FlushWork`/`FlushCaching` e preservar a indicação de build adiado
  (`vk_rasterizer.cpp:1095–1134,1634–1643`, `vk_pipeline_cache.cpp:657–686`). Uma invalidação real tem de
  continuar chegando ao lookup do caminho normal. A aceitação do ganho segue pelo A/B de 32.81, `E + Park`,
  com o Bloco 1 nos dois braços, imagem e cauda conferidas.

**Rodou** — leitura de 32.81 e caminhos citados. Sonda C++ com `Samples::Presync` real e a regra do delta
modelada, controle e delta. Controle 3/4 WFIs aceitos, três débitos e um selo. Delta 4/4, um débito e um
selo. **Não rodou** — harnesses, mutantes e `msvc-check` por ser revisão de desenho. Jogo e A/B no Windows
pendem da implementação.

### 32.83 Parecer do diff do Bloco Crítico 1 (32.69) sobre `666d4d1..cd3d735` (revisor, 2026-11-21)

**Veredito** — lote bloqueado. [B] abertos — `BC1-B4` e `BC1-B5`. BC1-0 e PD2-SYNC-DIRTY conferidos no
escopo deste diff. As duas correções abaixo são de PD2-RT-MEMO e PD2-CARRY.

- **[B] `BC1-B4` (PD2-RT-MEMO)** — a identidade do memo é o endereço do `MemoryManager`. O cache vive no
  rasterizador, `Prepare` só limpa quando muda a geração, e `BindChannel` limpa apenas `rt_marked_memory`
  (`render_pages.h:156–224`, `vk_rasterizer.cpp:578–600,613–618,5226–5229`). A geração começa em 1 em cada
  espaço (`map_generation.h`), e `MemoryManager` já tem um identificador de instância (`memory_manager.cpp:38–45`).
  Após reciclar o endereço da instância, o primeiro draw no espaço novo pode pular a tradução do mesmo
  endereço GPU e deixar de marcar páginas físicas diferentes. Com `macro_query_reads=stale`, essa marca
  participa da decisão de ler um report sem alcançar R (`vk_rasterizer.cpp:3143–3159`). A sonda reproduziu
  o hit com o cache real, duas instâncias lógicas no mesmo armazenamento e a mesma geração. Fecha quando
  a troca de instância impedir esse hit. Testar reutilização do endereço do objeto com nova identidade,
  mesma geração e tradução distinta, e preservar hit entre draws do mesmo espaço.
- **[B] `BC1-B5` (PD2-CARRY)** — uma exceção no primeiro carry aborta o restante do trailer e o corpo do
  pacote (`vk_rasterizer.cpp:2080–2085,2157–2163,2298–2306`). `Channel::Loop` guarda a exceção, avança
  `played` e toca o próximo pacote. `WaitRenderAtFrontDrain` só espera `WaitForAllPosted`, que não observa
  a falha (`render_thread.h:304–321,525–550`, `vk_rasterizer.cpp:2104–2135`). No caminho de E, uma falha
  também pode deixar parte da fila local sem executar e o sinal de pendência descer no desenrolamento
  (`render_view.h:1006–1028`, `vk_rasterizer.cpp:2058–2077`). São novos pontos de perda de trabalho já
  aceito na mesma unidade, mesmo com a exceção do canal tratada em um empréstimo futuro. Fecha com
  protocolo que preserve a ordem de todo trabalho aceito ou interrompa explicitamente os consumidores
  dependentes em E, R e na Frente. Injetar falha no primeiro de dois carries em R, com draw no mesmo
  pacote, pacote seguinte enfileirado e dreno da Frente. Cobrir também a falha durante o dreno em E.
- **[D] `BC1-D11` (estudo 7.1)** — `front_waiting` também sinaliza `WaitForSpace`, que só precisa de
  vaga no anel da Frente. `StoreConsumed` pode esperar slot em R ao postar `CarriedOnly` antes de avisar
  a Frente que já há vaga em E (`gpu_split.cpp:248–305`, `vk_rasterizer.cpp:1930–1951,2035–2055`).
  Separar espera por espaço do pedido de drenar carry. Medir pacotes avulsos por motivo (fila cheia,
  ociosidade ou dreno), além de ops avulsas: `carried_alone` soma `slot.carried.Size()`, e a meta <500/s
  do estudo é de pacotes. Conferir `StoreConsumed` sem dreno sob pressão do anel e o dreno já em dia.
- **[D] `BC1-D12` (estudo 7.3–7.5)** — confirmar custo com stats desligadas. `CarryOp` publica
  `has_pending_carried=true` a cada aceite, inclusive dentro de um trailer já pendente
  (`vk_rasterizer.cpp:1997–2019`). `CallMultiMethod` incrementa o epoch na entrada e volta a incrementá-lo
  em cada `CallMethod` do ramo genérico (`maxwell_3d.cpp:641–707`). Preservar publicação por transição
  e conferir as entradas que se delegam ao mesmo funil. O contador de mutações cobre os cinco sítios
  do ledger e `Pressure(true)` fica sob demanda. Medir releituras por motivo, recusas de samples e
  `sync_view_skipped`, porque uma queda de `Park` sozinha não comprova queda do custo de E.
- **A/B do Bloco 1.** Comparar Combo antes e depois do lote na mesma cena e política, pelo método de
  `measurement.md`. Conferir queda de trabalho de E mais `Park`, com `query`, `packet slot`, `draw slot`,
  taxa de pacotes e drenos/espera por espaço da Frente discriminados. Usar as metas do estudo 4, 6 e 7
  como referências, com imagem, cauda e zero alarmes de correção. WFI e Mesh são alvos do Bloco 2.
  Publicar o custo medido antes de atribuir ao lote o ganho de FPS.

**Rodou** — leitura dos cinco commits e do estudo, duas sondas C++ com os helpers de produção: hit após
reciclar o endereço e avanço do canal após falha injetada no carry. As sondas não executam o rasterizador.
**Não rodou** — harnesses, mutantes e `msvc-check` já relatados em 32.69. Build/jogo no Windows e A/B pendentes.

### 32.87 Parecer do micro-delta de BC1-B5 (32.86) sobre `53a880fd` (revisor, 2026-11-21)

**Veredito** — BC1-B5 fechado e diff do Bloco Crítico 1 aprovado. [B] abertos — nenhum.
Validação em jogo e A/B pendentes (32.83).

- **BC1-B5.** `MacroQueryReadIsStale` inclui o halt no predicado. Se E observa o halt na decisão,
  `FlushRegion` segue para `CatchUpRender` e lança. Se a decisão já aceitou o hit, a checagem antes
  do retorno intercepta o halt publicado entre as duas leituras. Isso impede o retorno ao
  `ReadBlockImpl` para a cópia do report nos dois casos
  (`render_view.h:1114–1134`, `vk_rasterizer.cpp:1399–1420,3147–3180`, `memory_manager.cpp:488–508`).
  Com o halt desligado, o hit elegível acrescenta duas leituras acquire e nenhuma espera por R.
- **Cobertura e medição.** O teste modela a borda da cópia nos três casos e a sonda de 32.86 exercitou
  o trecho de produção, inclusive o mutante da checagem final. Permanecem os critérios de 32.83 para
  `E + Park`, `CarriedOnly` por motivo, espera da Frente, imagem e cauda.

**Rodou** — leitura do diff de `53a880fd`, do teste e do relato 32.86, sem repetir as suítes, os mutantes
e o `msvc-check` já relatados. **Não rodou** — build completo, jogo e A/B no Windows.

### 32.89 Desenho do Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`) — desbloqueio de `F ↔ E` e `UBO_KEEP` (planejador, 2026-11-21; sobre `f79e495`, rótulo `32.88` reservado ao relato do Bloco Crítico 2)

**Objetivo (medido em `critical-path-study.md` 2, 4 e 6):** atacar os gargalos medidos de **`F ↔ E / GPU Host`** e do **trabalho de `E` nos uniformes** (ganho simultâneo na Base+`pin` e no Combo, alvo conjunto de **−5,5 a −8,0 ms/quadro**), sem tocar em nenhuma thread fora do caminho crítico e preservando integralmente todas as invariantes dos Blocos 1 e 2 (`32.65`–`32.87`).

#### 0. Verificação prévia no código e retirada de `C3-E4` (`critical-path-study.md` 4 e 6)
- **Conclusão retirada (verificado em `maxwell_3d.cpp:775`, `query_cache.h:377`, `acquire_answer.h:536,599–618` e log `103726`):** `Maxwell3D::ProcessQueryGet()` **já** publica `Producer::Report3D` via `PublishScope` → `PublishLandedReport`, e `AcquireAnswer::OnPoll` **já** usa a válvula de 1 ms para `AcquireGequal`. Os `1.052 polls/s` e `353/s fresh + 333/s polls` com alvo já publicado em `103726` são **`OpAcquireEqual`** (`waits without a drain 0/s, valve drains 0/s`), onde `C3-E1-B1` (`32.22`) e `Lote1-B1` (`32.27`) já provaram quebra de boot/reset por CPU. Portanto **`C3-E4` sai do Bloco Crítico 3** e entra no lugar **`FM-1`** (Gargalo 1.3 de `critical-path-study.md` 4, medido em `8,00%` da Frente em `operator new`/`free_base`).

#### 1. Commit 1 — `LW-2b`: escrita de CPU limpa só as palavras tocadas em `ListPageCopies` (contrato; Gargalo 1.1)
- **Problema medido (`critical-path-study.md` 2 e 4; `103726`):** `NoteListPageBufferMutation(..., MutationKind::Cpu)` (`buffer_cache.h:214,2471`) marca a página inteira de 4 KiB como `stale = true` em `ListPageCopies::Table::NoteMutation` (`list_page_copies.h:65–87`), derrubando **1.572–1.885 páginas/s (47–63%)** para `DownloadMemory` + `runtime.Finish()` (`127–159 Finish()/s`, `22,8–28,4 ms/s`), quando a CPU apenas escreveu cabeçalhos em outra sub-faixa da mesma página de 4 KiB.
- **Contrato (`src/video_core/buffer_cache/list_page_copies.h`):**
  1. Em `Entry`: manter `WordSet cpu_cleared_since_producer{}` (128 B por página conhecida de lista; hoje ~41 páginas = ~5 KiB).
  2. Em `NoteMutation(address, size, kind)`:
     - Se `kind == MutationKind::ProducerCopy`: `++entry.writes; entry.producer_writes = entry.writes; entry.cpu_cleared_since_producer.reset();` e enfileira em `pending` (como hoje).
     - Se `kind == MutationKind::Cpu`: para cada página `P` tocada por `[address, address + size)`, calcular a faixa de palavras de 32 bits **arredondada para fora**: `word_from = local_start / 4`, `word_to = (local_end + 3) / 4`.
       - **Não** setar `entry.stale = true` e **não** incrementar `entry.writes`.
       - Se `entry.has_copy`, resetar `[word_from, word_to)` em `entry.covered`.
       - Se há cópia pendente de `RecordCopy` (`entry.producer_writes > entry.copy_writes`), setar `[word_from, word_to)` em `entry.cpu_cleared_since_producer`.
     - Para todas as demais mutações (`Draw`, `Inline`, `Clear`, `Upload`, `Delete`): comportamento idêntico ao atual (`++entry.writes; entry.stale = true; entry.stale_kind = kind;`, com `Retire` em `Delete`).
  3. Em `RecordCopy(...)`: após copiar `covered`, aplicar `entry.covered &= ~entry.cpu_cleared_since_producer; entry.cpu_cleared_since_producer.reset();`.
- **Prova de exatidão nos 4 casos:**
  - *Disjunta ($C \cap \text{gpu\_words} = \emptyset$):* `gpu_words` continua $\subseteq \text{entry.covered}$ → `Verdict::Hit`; `SnapshotGpuWrittenLists` pula `DownloadMemory` da página e `snapshot.Build` só lê do `staging` as sub-faixas em `ForEachGpuWritten` (intocadas pela CPU); bytes da CPU ficam em `device_memory`.
  - *Sobreposta alinhada via `CachedWriteMemory` → `RetireCpuWrite`:* removida tanto de `gpu_words` quanto de `entry.covered` → palavras restantes da GPU continuam `Verdict::Hit`.
  - *Sobreposta desalinhada (1–3 B numa palavra da GPU) ou via `WriteMemory` (sem `RetireCpuWrite`):* o arredondamento para fora limpa a palavra em `entry.covered` enquanto ela segue em `gpu_words` → `(gpu_words & ~entry.covered).any()` → **`Verdict::FallbackIncomplete`** → fallback seguro para `DownloadMemory`.
  - *Preserva `split.Drain()` e `gpu_list_reads=verify`:* **não** pula `split.Drain()` em `SnapshotGpuWrittenLists` (evita corrida com `E` em `list_page_copies`/`buffer_cache.mutex`, respeitando `PD2-E4-B8`); `gpu_list_reads=verify` continua comparando 100% dos bytes compostos contra `DownloadMemory`.
- **Contadores + testes + mutantes (`command-list-harness` / `list_page_copies`):** contador `copy_hits_after_cpu` (com stats ligadas); testes cobrindo escrita CPU disjunta (`Hit`), sobreposta alinhada (`Hit`), sobreposta desalinhada (`FallbackIncomplete`), escrita CPU antes de `RecordCopy` (`cpu_cleared_since_producer`), e `Draw`/`Inline`/`Clear`/`Upload`/`Delete` continuando `FallbackStale`; mutante que pula o reset de `entry.covered` em `Cpu` e mutante que arredonda para dentro têm de falhar.

#### 2. Commit 2 — `FM-1`: eliminar `operator new`/`free` por macro na Frente (`FrontRunMacro`, localizada; Gargalo 1.3)
- **Problema medido (`critical-path-study.md` 4, perfil `824fb44e`):** `FrontRunMacro` consome **16,15% da thread Frente**, dos quais **`8,00%` (`~2,0 ms/quadro`)** são `operator new` + `free_base` em `TuringMacroInterpreter::MemoryRead` (`macro_turing.h:32`, `std::function<bool(u64, std::span<Word>)>`) porque o lambda `[&]` em `maxwell_3d.cpp:1396` captura 9 referências (72 B > SBO de 32 B do MSVC) e aloca no heap em **toda** chamada de macro mesmo quando ela nunca lê memória; além disso, `FrontCallMultiMethod` (`maxwell_3d.cpp:1179`) copia argumentos em `fs.parameters` mesmo quando a chamada chega inteira numa única entrada.
- **Contrato (`src/video_core/macro_turing.h`, `macro_turing_jit.h`, `maxwell_3d.cpp`, `kepler_compute.cpp`):**
  1. Substituir `std::function<bool(u64, std::span<Word>)>` em `TuringMacroInterpreter::MemoryRead` (e `TuringMacroJit::MemoryRead`) por um view não-dono trivialmente copiável **`MemoryReadView`** (16 B: `void* context; bool (*invoke)(void*, u64, std::span<Word>);`, construível a partir de qualquer callable lvalue sem alocação; `explicit operator bool() const noexcept`).
  2. Em `Maxwell3D::FrontCallMultiMethod` (`maxwell_3d.cpp:1175–1184`): quando `fs.parameters.empty() && amount == methods_pending`, passar `std::span<const u32>{base_start, amount}` diretamente para `FrontRunMacro(system, split, fs, params)` sem copiar para `fs.parameters`. Mesmo ajuste em `KeplerCompute::FrontRunMacro` para `MemoryReadView`.
- **Verificação:** `static_assert(std::is_trivially_copyable_v<MemoryReadView> && sizeof(MemoryReadView) <= 16)`; teste unitário de `MemoryReadView` + `FrontRunMacro` (1-shot span direto, multi-chunk em `fs.parameters`, macro que lê memória e macro que não lê memória) com contador de alocações = `0`.

#### 3. Commit 3 — `BC-U2`: reuso L1 de stream de UBO por geração de escrita (`uniform_stream_reuse=keep`, contrato; Gargalo 3.4)
- **Por que `BC-U1` (`32.35`) regrediu e como `BC-U2` evita a armadilha (`critical-path-study.md` 4 e `xFritchx` `FRITCHII_ONEF_UBO_KEEP=2`):** `BC-U1` lia os bytes do jogo e fazia `memcmp` contra uma arena de **2,46 MiB** (estourando o L2 de 512 KiB). `BC-U2` mantém **1 entrada por slot `(stage, index)`** (5 × 18 = **90 slots × 48 B ≈ 4,3 KiB**, 100% no cache L1), **sem ler memória do jogo e sem `memcmp`** no hit.
- **Contrato (`src/core/policy_registry.h`, `src/video_core/buffer_cache/uniform_stream_reuse.h`, `memory_tracker_base.h`, `buffer_cache.h`):**
  1. **Política (amplia `uniform_stream_reuse`, padrão segue `off` até A/B Windows):** acrescentar modos `Keep = 3` (`keep`) e `KeepVerify = 4` (`keep-verify`) em `Core::Policy::UniformStreamReuse` e `VideoCommon::UniformStreamReuse::Mode` (`docs/env-switches.md` atualizado no mesmo commit).
  2. **Estrutura `UniformKeepTable<Ref>` (em `uniform_stream_reuse.h`, membro de `BufferCache`, sob `buffer_cache.mutex`, zero estado global):**
     - `struct Slot { Ref ref{}; u64 tick{}; u64 device_addr{}; u64 dirty_gen_sum{}; u32 size{}; bool tracked{}; bool valid{}; };` (`90` slots em `std::array`).
     - No caminho `use_fast_buffer` de `BindHostGraphicsUniformBuffer` (`buffer_cache.h:1377–1385`, fora de `IS_OPENGL`, `size > 0`, `!IsRegionGpuModified(device_addr, size)`, sem probes `Full` de `Descriptors`/`Storage`):
       - Lê `const bool tracked = !memory_tracker.IsRegionCpuModified(device_addr, size);` e `const bool has_sum = tracked && memory_tracker.DirtyGenerationSum(device_addr, size, sum);`.
       - **Hit (`provable`):** `slot.valid && slot.tracked && tracked && has_sum && slot.device_addr == device_addr && slot.size == size && slot.dirty_gen_sum == sum && slot.tick == runtime.StreamEpoch()`.
       - Em `KeepVerify`: compara `slot.ref.mapped` contra os bytes reais do jogo (`std::memcmp`, contando `verify_mismatches` — **deve ser 0** + `LOG_ERROR` com orçamento) e segue o bind normal.
       - Em `Keep`: chama `runtime.RebindStreamUniform(slot.ref, size)` diretamente (**0 `ReadBlockUnsafe`, 0 `memcpy`, 0 alocação no stream buffer**).
       - No miss: faz o bind normal (`BindMappedUniformBuffer` + `ReadBlockUnsafe`, sem cópia intermediária em arena) e grava `slot = {runtime.LastStreamUniformRef(), epoch, device_addr, sum, size, tracked, has_sum}`.
  3. **Cobertura completa de escritores sobre páginas limpas (`MemoryTracker::RaiseDirtyGenerationRange(device_addr, size)`):**
     - Escritas da CPU do jogo em página limpa (`!IsRegionCpuModified`) já armadilham via `OnCPUWrite` → `MarkRegionAsCpuModified` → `RaiseDirtyGeneration()`. Página já `CpuModified` tem `tracked == false` e nunca dá hit.
     - Para cobrir escritas do motor/cache que não passam por `MarkRegionAsCpuModified` (ex.: `InlineMemory`, `CachedWriteMemory` no ramo de upload sem delegar a `WriteMemory`, `DownloadMemory` ao baixar bytes GPU→RAM e limpar `GpuModified`, `ClearBuffer`, `CopyBuffer`), chamar `memory_tracker.RaiseDirtyGenerationRange(addr, size)` (1 loop sobre os managers existentes em `top_tier`, sem criar managers novos).
     - `WriteBlockCached` / `WriteBlockCachedMemo`: se há buffer registrado na página (`has_host_buffer == true` é condição de `use_fast_buffer`), `QuietCommandWrite` retorna `false` e o caminho chama `BufferCache::WriteMemory` → `MarkRegionAsCpuModified` → `RaiseDirtyGeneration()`.
  4. **Compatibilidade com `render_thread=on` e Blocos 1–2:** roda inteiramente em `E` sob `buffer_cache.mutex`, usando `runtime.StreamEpoch()` / `RebindStreamUniform()` já validados em `BC-U1`; **zero travas novas, zero pacotes extras, zero `Park`**.
- **Testes + mutantes (`frame-stats-harness` / `render_view.cpp` ou `uniform_stream_reuse`):**
  - Hit na mesma época/endereço/geração (`tracked == true`); miss em mudança de `tick` (época do stream), mudança de `device_addr`/`size`, página `CpuModified` (`tracked == false`), e após `RaiseDirtyGenerationRange` (simulando `InlineMemory`/`DownloadMemory`/`WriteMemory`); `KeepVerify` acusando divergência injetada (`verify_mismatches == 1`).
  - Mutantes removendo checagem de `tracked`, `tick == epoch` ou `dirty_gen_sum` têm de falhar por asserção.

#### 4. Garantia anti-regressão contra `critical-path-study.md` e protocolo de A/B Windows
- **Nenhuma armadilha de `critical-path-study.md` 7 é reintroduzida:** `StoreConsumed`, `CarriedQueue`, `Channel<64>`, `SamplesPostBudget`, `DrainCarriedOnEngine` e `CatchUpRender` não são tocados; `BC-U2` usa 4,3 KiB em L1 (vs 2,46 MiB de `BC-U1`) e entra sob política `keep`/`keep-verify` (padrão `off`).
- **A/B no Windows (sacada do Ocarina, `measurement.md`):**
  1. `LW-2b`: primeiro `gpu_list_reads=verify` (`0` divergências); depois `cut` normal medindo queda de `FallbackStale(Cpu)` (`1.572–1.885/s`), `Finish()/s` (`127–159/s`), `front time on GPU-written lists` e `back idle`.
  2. `FM-1`: queda de `FrontRunMacro` / `drain end to next publish` (`61–65 µs`) sem estatísticas.
  3. `BC-U2`: primeiro `uniform_stream_reuse=keep-verify` (`verify_mismatches == 0` e taxa de `provable/s`); depois `keep` vs `off` medindo queda no tempo útil de **`E`** (e total `E + Park` no Combo), imagem e cauda. Só vira padrão após A/B positivo.

### 32.90 Parecer do desenho do Bloco Crítico 3 (32.89) sobre `8f8d0ce` (revisor, 2026-11-21)

**Veredito:** bloqueado. [B] abertos: BC3-B1, BC3-B2, BC3-B3, BC3-B4. A retirada de `C3-E4` está confirmada
(`maxwell_3d.cpp:773–777`, `acquire_answer.h:536–540,599–618`). Nenhuma armadilha de `critical-path-study.md` 7 é
tocada. `LW-2b` está exato nos quatro casos, e conferi `list_page_copies.h:65–132`, `gpu_written_list.h:240–275` e
`buffer_cache.h:2467–2490,2623–2720`. Os [B] estão em `FM-1` (vida e alcance) e em `BC-U2`, que repete a forma de `BC-U1`.

- **[B] BC3-B1 (`FM-1`, vida da view):** `MemoryRead` é o alias de quatro sítios que fazem
  `const MemoryRead memory_read = [&]...`: `maxwell_3d.cpp:1396,1618,1785` e `macro.cpp:1357`. Com uma view não-dona, a
  view guarda o endereço de um lambda temporário, que morre ao fim da declaração. A view fica pendurada no hit de
  memória da macro. O desenho cita `kepler_compute.cpp`, que não constrói `MemoryRead`, e omite `macro.cpp`. Fecha
  quando: o construtor a partir de rvalue é `= delete`. Os quatro sítios passam a usar lambda nomeado + view.
  `macro.cpp` entra na lista de arquivos. Um `static_assert(!std::is_constructible_v<MemoryReadView, L&&>)` entra no teste.
- **[B] BC3-B2 (`FM-1`, span 1-shot):** `FrontRunMacro` lê `fs.parameters` também depois da execução.
  `consumed` (`maxwell_3d.cpp:1424`), a rota `macro_on_back` (`MOB::Decide`, `:1519`), `DeferWords` (`:1560`),
  `FrontVerifyAfter` (`:1565`) e `clear` (`:1567`) dependem dele. Se um deles ficar em `fs.parameters` com o span direto,
  a macro vai ao back sem parâmetros e a imagem sai errada, sem erro. Fecha quando: o desenho diz que `FrontRunMacro`
  recebe `std::span<const u32>` e lista todo uso acima como lido dele. O teste cobre o 1-shot com
  `macro_on_back=on` e `verify`.
- **[B] BC3-B3 (`BC-U2`, cobertura não fechada):** o caminho rápido de hoje lê a memória do jogo a cada bind
  (`buffer_cache.h:1394–1396`). Por isso ele é imune a escritas que o rastreador não vê. `keep` troca essa base pela
  confiança no rastreador, mas a lista de escritores termina em "ex.:". Há escritores fora dela sem
  `MarkRegionAsCpuModified`. O download de buffer do cache de texturas usa `WriteBlockUnsafe`
  (`texture_cache.h:1355`). O preenchimento `remap_const` de 1 ou 2 bytes em `maxwell_dma.cpp:107` escreve sem aviso
  algum. Sem um inventário fechado, a afirmação "Cobertura completa" fica como hipótese (5.4). Um escritor esquecido gera
  uniforme velho sem contador (5.1). Fecha quando: há um inventário fechado das escritas na memória do jogo em
  `src/video_core` e nos serviços (`WriteBlockUnsafe`, `Write<T>`, `device_memory.Write*`). Cada escritor sobe a geração
  ou tem prova e contador de que não cai em página de UBO, com um teste por subida nova. A alternativa é declarar `keep`
  como mitigação relaxada (4.1), que só é selecionável enquanto o inventário não fecha.
- **[B] BC3-B4 (`BC-U2`, a armadilha de `BC-U1`, `32.35`):** `keep` acrescenta `IsRegionCpuModified` +
  `DirtyGenerationSum` em cada bind (~15 mil por quadro: 2.902 draws × 5,34 UBOs). O hit exige `tracked`. Toda página de
  UBO que o motor escreve por CB data vira `CpuModified`, pelo caminho `WriteBlockCached(Memo)` → `FlushCaching` →
  `WriteMemory`, e o caminho rápido nunca a limpa, porque não chama `SynchronizeBuffer` (`buffer_cache.h:1376–1396`).
  A taxa de hit é então uma premissa não medida, num custo por draw em `E`. É a forma exata que regrediu em `BC-U1`. A
  estrutura ampliada já tem `MissStreakLimit`/`BypassBinds` (`uniform_stream_reuse.h:28–30`), mas o desenho não os leva
  para `keep`. Fecha quando: `keep` e `keep-verify` usam o bypass por sequência de misses e não tocam a tabela de 2,46 MiB.
  `keep-verify` conta as recusas por causa (`untracked`, geração, tick, endereço/tamanho). A rodada no Windows tem uma
  condição de parada escrita: com `provable/s` abaixo do limiar que o planejador fixar, não há A/B de `keep`.
- **[D] BC3-D1 (`LW-2b`, premissa do ganho):** `Finish()` é por corte. Uma única página do corte que caia por `Upload`,
  `Clear` ou `Inline` (~200/s) ou por `Incomplete` mantém o `Finish`. `stale_kind` guarda a última mutação, então a
  página `Cpu` que depois recebe `Upload` continua stale. Alternativa: na rodada, contar os cortes cujo único motivo de
  queda era `Cpu`, e acompanhar `FallbackIncomplete` e `Upload` depois de `LW-2b`.
- **[D] BC3-D2 (`LW-2b`):** mais hits geram mais espera de tick de cópia com o mutex preso
  (`ServeListPagesFromCopies`, hoje 42–70 ms/s). O ganho é `Finish` menos essa espera. Medir `copy_wait_ticks` junto.
- **[D] BC3-D3 (metas):** os −2,5 a −3,5 ms de `LW-2b` no estudo (`critical-path-study.md` 4, 1.1 ii) incluíam cortar o
  `split.Drain()`, que o desenho preserva. A meta conjunta de −5,5 a −8,0 ms fica, portanto, otimista. Com a saída de
  `C3-E4`, o maior item de `F ↔ E` (1.2, acquires `equal`, 686 + 1.052/s) fica sem dono. Alternativa: registrá-lo em
  `plan.md` ou `backlog.md`.
- **[D] BC3-D4 (`FM-1`, diagnóstico):** o estudo atribui o `new`/`free` a `std::vector`, mas `fs.parameters` usa
  `clear()` e mantém a capacidade (`maxwell_3d.cpp:1425`). A causa via `std::function` é plausível, mas é hipótese. O SBO
  do `std::function` do MSVC x64 é de 56 B, não de 32 B (hipótese, não conferida aqui), e com 9 refs (72 B) a alocação
  continua. Pare se: o perfil depois de `FM-1` ainda mostrar `operator new` sob `FrontRunMacro`. O contador de alocações
  do teste fica num TU próprio.
- **[D] BC3-D5 (`FM-1`, Fenômeno 2):** cortar tempo de `F` só rende se `E` espera `F`. Medir o `back not busy` e o
  `drain end to next publish`, não só a fatia de `FrontRunMacro`.
- **[D] BC3-D6 (`BC-U2`):** `StreamEpoch()` é `scheduler.CurrentTick()` (`vk_buffer_cache.cpp:1289`), lido em `E`. Com
  `render_thread=on`, R grava o draw postado depois. Rodar `keep-verify` também no Combo. O `FlushCaching` antes de todo
  bind (`vk_rasterizer.cpp:1173,1770,2228`) é o que torna a escrita de CB data visível ao rastreador. Escrever isso como
  invariante, com teste.
- **[D] BC3-D7 (circuit breaker):** `LW-2b` é a 3ª tentativa nas listas e `BC-U2` é a 2ª nos UBOs. As duas miram causas
  medidas, então não recomendo parar. Cada uma ganha um "Pare se" no desenho fechado.
- **Fora do diff:** nada.

**Rodou:** só leitura (desenho, estudo e código citado). **Não rodou:** harnesses e mutantes (desenho, sem código);
logs `103726`/`103343` não estão no repositório, e os números do estudo foram aceitos como relatados.

### 32.91 Complemento do parecer 32.90: o Bloco Crítico 3 contra os Blocos 1 e 2 (revisor, 2026-11-21, sobre `08dbb74`)

**Veredito:** continua bloqueado por BC3-B1–B4. Nenhum [B] novo. O cruzamento foi feito com o Bloco 1 entregue
(`52015f3`, `63d6a6c`, `cd3d735`, `c61e87b`, `53a880f`) e com o desenho fechado do Bloco 2 (`32.72`, `32.76`, `32.78`,
`32.81`), que ainda está em implementação.

- **[D] BC3-D8 (`BC-U2`, thread):** "roda inteiramente em `E`" (32.89, 3.4) é falso. Nos corpos emprestados, R roda o
  draw inteiro: `LendDraw`, `vk_rasterizer.cpp:1337–1356`, para `DrawIndirect`, `DrawTexture` e o que o `RT-M1` ainda
  devolve ao legado. O bind de UBO roda então em R, sob `buffer_cache.mutex`. A tabela fica serializada pelo mutex, mas o
  contrato tem de dizer "E ou R, sob o mutex", sem assert de thread. O `keep-verify` também roda em R.
- **[D] BC3-D9 (`BC-U2`, vida da região reusada):** o hit com `slot.tick == StreamEpoch()` é seguro sob
  `render_thread=on` por causa do `CappedTicks` do Bloco 1 (`PD2-E4-B3`, `render_thread.h:832–872`,
  `vk_scheduler.h:249–256`). `Free(T)` exige um cap `C > T` completo. Quando um cap desses é publicado, o tick aberto já é
  maior que `T`, e o reuso seguinte erra o tick. Logo, todo reuso com tick `T` é gravado num tick que esse cap cobre. A
  prova depende de `StreamEpoch()` e do cap lerem a mesma fonte (`master_semaphore->CurrentTick()`,
  `vk_buffer_cache.cpp:1289`). Alternativa: o desenho fechado cita essa dependência no lugar de "já validados em `BC-U1`".
  Um teste prova que o reuso depois da publicação de um cap maior que `T` dá miss.
- **[D] BC3-D10 (`BC-U2`, `keep-verify`):** a comparação contra `slot.ref.mapped` lê memória de GPU write-combined. Foi
  isso que tornou lento o `verify` de `BC-U1` (registro, `ARGON-D1`). Ela distorce o tempo da rodada de `provable/s` e
  também roda em R (D8). Alternativa: só em `keep-verify`, guardar por slot um hash dos bytes em RAM no miss e comparar o
  hash dos bytes do jogo no hit.
- **[D] BC3-D11 (`BC-U2` com `PD2-WFI`):** com o WFI postado, R copia os valores de query para destinos que E obteve.
  O hit do `keep` (e o caminho rápido de hoje) só fica certo se E marcar esses destinos como `GpuModified` na obtenção,
  antes do próximo bind, e não quando R toca. Alternativa: o desenho fechado do Bloco 3 cita isso como dependência do
  Bloco 2, e o `keep-verify` roda no Combo com o WFI postado.
- **[D] BC3-D12 (`LW-2b` no Combo):** a cópia do produtor não é gravada com pacote em jogo ou comandos abertos (AUD-D1,
  `RecordListedPageCopies`, contador `copy_skipped_unordered`, log em `c204388`). Um tick não submetido também recusa
  (`copy_fallbacks_tick`). O `RT-M1` e o `PD2-WFI` aumentam o trabalho postado. O ganho de `LW-2b` no Combo fica limitado
  por esses dois contadores, que entram na rodada ao lado de `FallbackStale(Cpu)`. A preservação do `split.Drain()` e do
  `ThrowIfFatalHalt` nos três ramos de `WaitListCut` (32.81) não muda: `ServeListPagesFromCopies` roda depois.
- **[D] BC3-D13 (`FM-1` com o Bloco 1):** não há conflito. O `++view_epoch` de `PD2-SYNC-DIRTY` fica no `CallMultiMethod`
  e no `ProcessMacro` do lado de trás (`c61e87b`). O `FrontCallMultiMethod` não o toca, e o corpo do lambda de leitura,
  incluindo o caminho do halt de `BC1-B5` via `FlushRegion`, só passa a ser chamado pela view. O sítio de
  `maxwell_3d.cpp:1618` roda em E (`macro_on_back`), então o `FM-1` também tira alocação de E, desde que BC3-B1 feche.
  Tanto `task` quanto `mesh` (`RT-M1`) ocupam os slots de estágio de vértice e de tesselação (`vk_graphics_pipeline.cpp:165`). Os misses
  entre draws de mesh e de vértice são esperados e corretos, porque a chave tem endereço, tamanho e geração.
- **[D] BC3-D14 (ordem):** o Bloco 2 edita `buffer_cache.h` (gancho de `RetainCommandBuffer` em `DeleteBuffer`) e o
  `BufferOperations` do WFI, e o Bloco 3 edita o mesmo arquivo (`BC-U2`, as subidas de geração e `LW-2b`). Por
  `AGENTS.md` 2, o Bloco 3 só vai ao codador depois que o relato 32.88 entrar no `dev`, e sobre ele.

**Rodou:** só leitura (os commits do Bloco 1 citados, o código e as seções do Bloco 2). **Não rodou:** o código do
Bloco 2, que não está no `dev`; harnesses e mutantes (desenho).

### 32.92 Delta do Bloco Crítico 3 (`BC3-B1`..`BC3-B4` e `BC3-D1`..`BC3-D14`) sobre `f1eca64` (planejador, 2026-11-21)

Fecha os quatro `[B]` de `32.90` e incorpora os `[D]` de `32.90`/`32.91` (`LW-2b` já aprovado em `32.90`; `32.88` segue reservado ao relato do Bloco Crítico 2; por `BC3-D14`, o Bloco 3 só vai ao codador **depois** que `32.88` entrar na `dev`).

1. **`BC3-B1` (`FM-1`, vida da view e os 4 sítios reais):**
   - `MemoryReadView` (`src/video_core/macro_turing.h`): construtor genérico só aceita lvalue (`template <class F> MemoryReadView(F& callable) noexcept`) e **deleta rvalues** (`template <class F> MemoryReadView(const F&&) = delete;` / `!std::is_lvalue_reference_v`).
   - **Lista exata dos 4 sítios** que constroem `MemoryRead` (removido `kepler_compute.cpp`, incluído `src/video_core/macro/macro.cpp`): `maxwell_3d.cpp:1396`, `maxwell_3d.cpp:1618`, `maxwell_3d.cpp:1785` e `macro.cpp:1357`. Todos passam a usar **lambda nomeado** (lvalue que vive até depois de `Execute`/`ExecuteDecoded`) + `MemoryReadView{memory_read_fn}`.
   - **Testes obrigatórios:** `static_assert(!std::is_constructible_v<MemoryReadView, L&&>);`, `static_assert(std::is_trivially_copyable_v<MemoryReadView> && sizeof(MemoryReadView) <= 16);`, e contador de alocações = `0` em TU próprio (`BC3-D4`).

2. **`BC3-B2` (`FM-1`, span 1-shot em `FrontRunMacro` e `FrontRunOnBack`):**
   - `FrontRunMacro(Core::System& system, VideoCommon::GpuSplit& split, FrontState& fs, std::span<const u32> params)` e `FrontRunOnBack(system, split, fs, start, params)` passam a ler **todo** acesso a parâmetros de `params` (nunca de `fs.parameters`):
     - `engine.native_jit->Execute(..., params, ...)` e `native_interpreter.ExecuteDecoded(..., params, ...)` (`maxwell_3d.cpp:1417,1421`);
     - `consumed = params.size()` (`:1424`);
     - `MOB::Decide(..., params)` (`:1519`), `DeferWords(..., params)` (`:1560`), `FrontVerifyAfter(..., params)` (`:1565`);
     - limpeza condicional `if (!fs.parameters.empty()) { fs.parameters.clear(); }` (`:1425,:1567`).
   - Em `FrontCallMultiMethod`: quando `fs.parameters.empty() && amount == methods_pending`, chama `FrontRunMacro(system, split, fs, std::span<const u32>{base_start, amount})`; demais casos acumulam em `fs.parameters` e passam `std::span<const u32>{fs.parameters}`.
   - **Teste obrigatório:** chamada 1-shot via `FrontCallMultiMethod` com `macro_on_back=on` e `macro_on_back=verify`, confirmando parâmetros íntegros no back e na verificação.

3. **`BC3-B3` (`BC-U2`, mitigação relaxada declarada + escritores cobertos + invariantes dos Blocos 1–2):**
   - **`uniform_stream_reuse=keep` declarado como mitigação relaxada (`AGENTS.md` 4.1, padrão `off`, só selecionável enquanto o inventário exaustivo de escritores em `src/video_core` e serviços não fecha; registrada em `plan.md` 4).** Promoção a padrão exige `keep-verify` zerado em jogo **e** fechamento do inventário.
   - **Subidas de geração (`MemoryTracker::RaiseDirtyGenerationRange(device_addr, size)`) com 1 teste por subida nova:** `BufferCache::InlineMemory`, `CachedWriteMemory` (ramo de upload que não delega a `WriteMemory`), `DownloadMemory`, `ClearBuffer`, `CopyBuffer`, download de buffer do cache de texturas (`texture_cache.h:1355`) e `remap_const` de 1–2 B (`maxwell_dma.cpp:107`).
   - **Invariantes cruzadas com Blocos 1 e 2 (`BC3-D6`, `BC3-D8`, `BC3-D9`, `BC3-D11`):**
     - *Thread (`BC3-D8`):* `UniformKeepTable` e `keep-verify` rodam em **`E` ou `R`, serializados por `buffer_cache.mutex`** (incluindo corpos emprestados de `LendDraw` em `R`), sem assert de thread.
     - *CB data (`BC3-D6`):* `FlushCaching()` roda antes de todo bind (`vk_rasterizer.cpp:1173,1770,2228`), tornando escritas de CB data visíveis ao rastreador (com teste).
     - *Vida da região sob `render_thread=on` (`BC3-D9`):* `slot.tick == StreamEpoch()` depende de `StreamEpoch()` e `CappedTicks` (`render_thread.h:832–872`, `vk_scheduler.h:249–256`) lerem a mesma fonte (`master_semaphore->CurrentTick()`, `vk_buffer_cache.cpp:1289`); teste prova que publicar um cap `> T` causa miss no reuso de tick `T`.
     - *Interação com `PD2-WFI` (`BC3-D11`):* `E` marca os destinos de query do WFI como `GpuModified` na obtenção em `E` (antes do próximo bind), nunca apenas em `R`; `keep-verify` roda também no Combo com WFI postado.

4. **`BC3-B4` (`BC-U2`, anti-armadilha `BC-U1`, `keep-verify` em RAM e condições de parada `BC3-D1`..`D7`/`D10`/`D12`):**
   - **Bypass por sequência de misses + zero arena de 2,46 MiB:** `UniformKeepTable` (~4,3 KiB em L1, `std::unique_ptr` separado — **nunca** instancia nem toca a arena de 2,46 MiB de `BC-U1`) mantém `miss_streak[90]` e `direct_left[90]` (`MissStreakLimit = 8`, `BypassBinds = 64`): durante o bypass, **pula** `IsRegionCpuModified` e `DirtyGenerationSum` e vai direto ao bind normal.
   - **`keep-verify` sem ler memória WC (`BC3-D10`):** no miss, grava em RAM um hash de 64 bits dos bytes lidos do jogo (nunca lê `slot.ref.mapped` write-combined); no hit provável, calcula o hash dos bytes atuais do jogo em RAM e compara (`verify_mismatches`, **deve ser 0** + `LOG_ERROR` com orçamento).
   - **Contadores de recusa por causa:** `provable`, `kept`, `bypassed`, `miss_untracked` (`CpuModified`), `miss_gen`, `miss_tick`, `miss_range`, `verify_mismatches`.
   - **Condições de parada ("Pare se", `BC3-B4`, `BC3-D1`..`D5`, `BC3-D7`, `BC3-D12`):**
     - **`BC-U2`:** em `keep-verify` no Windows (Base+`pin` e Combo com WFI), se `provable/s < 25%` dos streamed binds **ou** `verify_mismatches > 0`, **não** há A/B de `keep` (para e registra em `findings.md`).
     - **`LW-2b`:** medir `Finish()/s`, `copy_wait_ticks`, `FallbackStale(Cpu)`, `FallbackIncomplete`, `Upload`, `copy_skipped_unordered`, `copy_fallbacks_tick` e cortes cujo único motivo de queda era `Cpu`. **Pare se:** `(Finish + copy_wait_ticks)` cair `< 0,5 ms/quadro` ou `gpu_list_reads=verify` acusar `> 0` divergências.
     - **`FM-1`:** medir `drain end to next publish`, `back not busy` e perfil sem stats. **Pare se:** o perfil pós-`FM-1` ainda mostrar `operator new` sob `FrontRunMacro`.
     - **Metas revistas (`BC3-D3`):** meta conjunta sem corte de `split.Drain()` e sem `C3-E4` revista para **−3,0 a −5,5 ms/quadro** (medida no Windows); acquires `OpAcquireEqual` (686 + 1.052/s) ficam como item aberto sem dono seguro em `backlog.md`.

### 32.93 Parecer do delta do Bloco Crítico 3 (32.92) sobre `8ca18eb` (revisor, 2026-11-21)

**Veredito:** bloqueado. [B] abertos: BC3-B5 e BC3-B6, os dois nascidos no delta. BC3-B1, BC3-B2 e BC3-B4 estão
fechados. BC3-B3 fecha na parte da declaração e da cobertura nomeada, mas a forma das duas subidas novas abre o
BC3-B5. Os [D] de 32.90 e 32.91 foram incorporados.

- **BC3-B1, fechado.** O overload `const F&&` deletado pega o rvalue. O lambda nomeado nos quatro sítios cobre a vida da
  view durante `Execute`/`ExecuteDecoded`, que são síncronos.
- **BC3-B2, fechado.** Todo uso listado (`maxwell_3d.cpp:1417–1425,1519–1567`) lê de `params`. O chamador por palavra
  (`:1159–1161`) passa `std::span{fs.parameters}`, e a troca de assinatura obriga isso na compilação.
- **BC3-B4, fechado.** O bypass vem antes das consultas ao rastreador, a arena de `BC-U1` não é instanciada, o verify usa
  hash em RAM, as recusas são contadas por causa e há um "Pare se" para cada item.
- **[B] BC3-B5 (subidas de geração fora do buffer cache, sem trava):** `dirty_gen` e `top_tier` são estado do buffer
  cache sem atomicidade de leitura e escrita (`word_manager.h:445–447`, `memory_tracker_base.h:162–181`). Eles só são
  coerentes sob `buffer_cache.mutex`. O `remap_const` de `maxwell_dma.cpp:107` roda em E sem trava nenhuma. O download
  de `texture_cache.h:1355` roda em `PopAsyncFlushes`, na thread de fences, com as duas travas
  (`fence_manager.h:327–332`), mas o cache de texturas não alcança o rastreador do buffer cache. "Chamar
  `MemoryTracker::RaiseDirtyGenerationRange`" nesses dois sítios vira corrida de dados (`AGENTS.md` 5.2) ou acoplamento
  novo entre os caches. Fecha quando: o desenho diz por qual entrada cada sítio sobe a geração. Por exemplo, um
  `BufferCache::NoteGuestWrite(addr, size)` que exige a trava, chamado em `maxwell_dma` por um método do rasterizador que
  toma `buffer_cache.mutex` com `CacheLockMark` (`PD2-E4-B2`), e no download do cache de texturas por um gancho chamado
  dentro do `PopAsyncFlushes` do `fence_manager`, onde a trava já está tomada. Fecha também quando o desenho diz que
  thread chama cada um e tem um teste sob TSan no `frame-stats-harness`.
- **[B] BC3-B6 (obrigações de 4.1 da mitigação `keep`, `planner.md` 5):** a linha do log com o valor efetivo falta.
  Hoje o construtor imprime `verify` para `Verify` e `on` para qualquer outro modo diferente de `Off`
  (`buffer_cache.h:79–96`), então `keep` sairia no log como `on` (`AGENTS.md` 5.6). Faltam também, escritos na
  declaração, o que fica relaxado e para quem e a evidência de que cabe. Por exemplo: "bytes de UBO podem ficar velhos
  se um escritor não inventariado tocar a página; o exato (`off`) custa os ~2 ms/f medidos em `stage buffers`" (32.35).
  Fecha quando: a linha do log nomeia `keep` e `keep-verify`, diz que é relaxado e aponta para 32.92, e a declaração em
  32.92 traz esses dois itens.
- **[D] BC3-D15 (`FM-1`):** `template <class F> MemoryReadView(F&)` também vence o construtor de cópia quando a origem é
  uma view lvalue não-const, porque `F` é deduzido como `MemoryReadView`. A view passa a apontar para outra view local.
  Hoje ainda funciona, porque o uso é síncrono, mas é um nível de indireção a mais e fica frágil. Alternativa: restringir
  com `requires (!std::is_same_v<std::remove_cvref_t<F>, MemoryReadView>)`.
- **[D] BC3-D16 (`BC3-D11`):** marcar os destinos do WFI como `GpuModified` em E é uma obrigação do código do Bloco 2,
  não do Bloco 3. Eu confiro na revisão do diff do Bloco 2 (32.88). Se o código só marcar em R, o `keep` não entra no
  Combo até que isso seja corrigido.

**Rodou:** só leitura (32.92 e o código citado). **Não rodou:** harnesses e mutantes (desenho).
