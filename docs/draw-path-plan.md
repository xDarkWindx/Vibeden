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
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional (26.2); PD-2 E1–E3 `aprovado`; E4 `aprovado` (B8 fechado, 29.21); **E4e (`handle_tables`) `bloqueado` (PD2-E4e-B1, 31.2); E5 `aprovado` (B1 32.5; B3/B4' 32.9); AUD-B1/AUD-D1..D7 e Lote 4 `aprovado` (32.58, 32.59); Bloco Crítico 1: diff `aprovado` (32.87), Windows pendente; Bloco Crítico 2 `aprovado` (32.102), Windows pendente; Bloco Crítico 3: LW-2b e FM-1 `aprovado`, BC-U2 `aprovado` (32.113), Windows pendente; Bloco 4: TC-M1 `aprovado` (32.113), Windows pendente, QC-1 `aprovado` (32.114), Windows pendente** | 24, 29 (registro), 31, 32 |
| C-3 | acquire respondido sem dreno (`acquire_answer`) e políticas `front_publish` / `quiet` | `verify` 0/0/0/0 e `noted` −3,1 ms em `71204fc` (30.7); `back-idle` −4,8 ms; `quiet` −2,0 ms; previsão de QMD na frente `retirado` (0–3/s); padrões virados no `dev`; `noted` `bloqueado` por C3-B3 (30.8); `back-idle` e `quiet` aprovados para `dev` | 27.1, 30–30.7 |
| CLH | conserto do `command-list-harness` no `dev` | `aprovado` no lote mecânico; harness restabelecido (30.8) | 33 |
| AFF/JCLK | afinidade de threads da GPU (`gpu_thread_placement`) e `CNTPCT` inline no Dynarmic | AFF e JCLK `aprovado` (34.5), ambos opt-in; validação Windows e A/B pendentes | 34 |
| RF | leitura do jogo em página de cache sem o caminho lento | `encerrado`: desligar `use_reactive_flushing` piora e quebra a imagem; as leituras são laço de espera | 20.2, 21 |
| RR1 | escritas de registrador 1 (`ring_shortcuts`) | medido (25): 0 divergências e nenhum ganho em quadro; fica como economia de travas | 23, registro 23.1, 25 |
| SP | pipeline sem parada global: espera forçada como tíquete (SP-T), entrega ordenada, acquire respondido pelo E, listas sem leitura de volta e corte E/R | SP-T `em desenho`: delta 32.129 (adota a forma do revisor: guarda de leitura e de publicação) com o revisor; SP-T-B2 e B3 fechados. A implementação espera a partida da SP-T-M. 1A e 1B `parado` (32.117). Em paralelo: desenho da camada 2 | 32.116 a 32.129 |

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

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)
### 32.102 Parecer do micro-delta final do Bloco Crítico 2 (`8d67976e`; relato 32.101) (revisor, 2026-11-22)

**Veredito:** aprovado. [B] abertos: nenhum. O diff do Bloco Crítico 2 (`8c6d838f`, `e5037e25`, `8d67976e`) está
aprovado e segue para o build e o A/B no Windows (32.81, `windows-pending.md`).

- **BC2-B6, fechado.** A obtenção dos destinos do WFI usa `WfiDestinationOperation`, que é `DoNothing`, como o legado.
  O `MarkUsage` ficou (`vk_rasterizer.cpp:3951–3955`). O teste modela o despacho de `ObtainCPUBuffer` com as estruturas
  reais de faixas, o registro de escritas e as mutações de LW-2, e lê a mesma constante que a produção. O mutante que
  repõe `MarkAsWritten` na constante cai.
- **BC2-D3, incorporado.** No `SyncValues` postado, um alvo nulo publica o halt, conta, registra no log e lança antes de
  desreferenciar (`vk_query_cache.cpp:1732–1736`). O lote não grava nada.
- **[D] BC2-D4:** o teste reproduz só três efeitos de `MarkWrittenBuffer` (faixas, registro, LW-2), e não o
  `QueueDownload` nem o `QuietPages`. Hoje isso basta, porque a prova é a constante compartilhada. Se a escolha deixar
  de ser uma constante, o teste tem de chamar o `ObtainCPUBuffer` real.

**Rodou:** só leitura do commit, do teste e do mutante contra 32.98 e 32.100. Não repeti a suíte e os mutantes de
32.101. **Não rodou:** build completo, jogo e A/B (Windows).

### 32.114 Parecer do micro-delta de QC-1 sobre `0991ef88` (revisor, 2026-11-22)

**Veredito:** aprovado no diff. [B] abertos: nenhum. BC4-B5 fechado.

- **BC4-B5 fechado:** a retirada fria deixa a lista existente vazia. A quente troca dois vetores já construídos
  com alocadores iguais. No STL 17.14, `swap` troca os proxies e os ponteiros, sem construir outro vetor.
  O alocador padrão continua nas duas instâncias de produção. O teste conta uma construção por `SignalFence`
  nas duas condições, a da inserção na fila. Os dois mutantes distinguem essa construção das que voltariam
  na retirada. [STL 17.14, `vector`](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/vector#L418)
- **Decisão do planejador conferida:** antes de QC-1, a inserção sob `guard` já chamava o construtor de
  movimento de `deque`, que aloca o proxy no modo Debug. Os modos de falha diferem: o construtor antigo
  podia propagar a exceção com o lock manual ainda tomado, e a construção do `vector` é `noexcept`.
  A inserção e sua exposição a OOM ficam como resíduo pré-existente para esta revisão. [STL 17.14, `deque`](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/deque#L704)
- A sonda com o produtor parado na reserva fria confirmou que a thread de fences ainda publica antes de
  liberar o produtor. O diff mantém os pontos de chamada da seção 7 de `critical-path-study.md`.
  Conferir no Windows a retirada em MSVC Debug e o perfil de alocação, `E + Park` e cauda do Ocarina.

**Rodou:** sonda assíncrona da reserva parada e leitura do diff, mutantes, código pré-QC-1 e STL alvo.
**Não rodou:** baterias relatadas em 32.112, build MSVC e A/B em jogo.

### 32.115 Rodada Windows dos Blocos Críticos 1–4 (`99a68c0626`), raio-X `CvTrace` e plano pós-Blocos 1–4 (planejador, 2026-11-22; `docs/logs/2026-11-22-blocos1-4-99a68c0/`)

**Evidência medida (`99a68c0626`, Ocarina sacada + FE praça, `Release` MSVC 19.51, 7 partidas guardadas + 2 perfis CPU + 4 capturas de jogo + captura Concurrency Visualizer `CvTrace` de 10,56 s):**
- **FPS sem stats (sacada, imagem limpa nos 4 anexos):**
  - **Base + `pin` + `keep`:** **`28 FPS` (`35,71 ms`, Avg `36,1 ms`, `1% low: 24,2 FPS`, `>40 ms: 14,8/min`)** — ganho de **+4 a +5 FPS (−7,3 ms/f)** contra `824fb44e` (`43,0 ms`).
  - **Base + `pin` + `keep` + `guest_counter_read=inline`:** **`28 FPS` (`35,71 ms`, Avg `36,2 ms`, `1% low: 24,3 FPS`)** — confirma o Fenômeno 2 (`CPUCore_0` em busy-wait fora do caminho crítico).
  - **Combo (`pin, render_thread=on, stale`):** **`26 FPS` (`38,46 ms`, Avg `39,5 ms`, `1% low: 21,3 FPS`, `>40 ms: 368,1/min`)**; com `keep`: **`26 FPS` (`38,46 ms`, `1% low: 21,5 FPS`)**; sem `pin`: **`25 FPS` (`40,28 ms`, `>40 ms: 759,5/min`)** (`pin` ajuda `+1 FPS` e corta jitter pela metade).
  - *(Descartada por defeito de roteiro, não guardada: `100032` combinou `EDEN_TEXTURE_TABLE_STATS=1` com `render_thread=on`, disparando `LendReason::Diagnostic` e emprestando 100% dos draws — `18,33 FPS`.)*
- **Veredito por bloco:**
  - **Blocos 1 e 2 (`095246`):** `Park` caiu `6,43 → 1,9 ms/f` (`44,0 ms/s`), `ring full 0/s`, `66.497/s` draws postados (99,4%), `draws lent 432/s` (0 Mesh, 0 IndexConversion), `WFI posted 1.318/s` (`wait for idle 2,5 ms/s`, `seals charged 36/s == recorded 36/s`, `target misses 0`), **0 alarmes**.
  - **Bloco 3 (`FM-1`, `BC-U2`, `LW-2b`):** `FM-1` zerou `operator new` em `FrontRunMacro`; `BC-U2` `keep-verify` zerou `verify mismatches` em **35/35 janelas** (`095104` Base e `095246` Combo com WFI, `provable ~87–90k/s` = ~25%, `bypassed 66%`); **`LW-2b` / listas (`094916`, `gpu_list_reads=verify`) ACIONOU O "PARE SE":** embora na sacada estacionária (`t>=101s`) os fallbacks `CPU` tenham zerado (`after CPU writes 4.635/s`), entre `86,448 s` e `97,900 s` houve **22 linhas logadas e `>= 1.024` entradas divergentes** (`157/s`, `94/s`, `18/s`), todas com `"snapshot of an earlier entry of this cut"` e `drained 0x00` vs snapshot antigo (`0x2a`/`0x04`/`0x8a`/`0x0f`/`0x0b`).
  - **Bloco 4 (`QC-1`, `TC-M1`):** `QC-1` zerou `operator new`/`std::deque` sob `CounterReportAt`; `TC-M1` levou `buffer arrays reused` a **`86,1%`** no Ocarina (`095412`) e `cbuf arrays reused` a **`99,7%`** de `25.193/s` no **FE (`100842`, `55,7 pairs / 47,9 unique views`, 0% inflação)**; `GPURender` caiu para `26,6%` busy (`~10,5 ms/f`).
- **Raio-X definitivo do gargalo (`CvTrace` Combo `99a68c0626` + perfis CPU Base/Combo):**
  1. **Preempção = `0,00%`** nas threads da GPU (`anexo-cvtrace-resumo-threads.csv`): todo o tempo fora de execução (`13908` `GPUBack` `28,6%`, `26496` `GPURender` `46,0%`, `18112` `GPU Front` `34,3%` sync + `13,7%` E/S) é bloqueio real, não falta de núcleo.
  2. **Culpado nº 1 capturado na pilha (`anexo-cv-18112-wait-list-copy-9ms.png`):** uma vez por quadro (~23% do quadro de `38,46 ms`), **`GPU Front` (`18112`) bloqueia por `9,2612 ms` em E/S** dentro de `MasterSemaphore::Wait` ← `BufferCacheRuntime::WaitSubmittedListCopyTick` ← `BufferCache::ServeListPagesFromCopies` ← `TakeGpuWrittenListSnapshot` ← `ProcessGpuWrittenEntry` — **com `split.Drain()` + `buffer_cache.mutex` tomados**, congelando em cascata **`GPUBack` (`13908`, 9 ms vermelho), `GPURender` (`26496`, 11 ms vermelho) e `VulkanWorker` (`25116`, 11 ms vermelho)** ao mesmo tempo (`anexo-cv-28936-fencemanager.png`, `anexo-cv-13976-front-18112-io.png`, `anexo-cv-25116-vulkanworker.png`).
  3. **Base+`pin`+`keep` (`28 FPS / 35,71 ms`, perfil CPU):** trabalho real de `GPUBack` = **`22,64 ms/f`** (`ProcessDraw` `13,39 ms` — `SimpleStorageSpec` `7,80 ms` + `SimpleVertexFragmentSpec` `3,01 ms`; `KeplerCompute` `2,77 ms`; `Maxwell3D` fora de draw `4,02 ms`; `Execute`/`SignalSyncPoint` `2,46 ms`); trabalho real de `GPU Front` = `11,88 ms/f`.
  4. **Dois achados adicionais do `CvTrace`:** `GPURender` (`26496`) fica até **`8,62 ms`** bloqueada esperando `GPUBack` (`13908`) verde (`anexo-cv-26496-channel-loop-8ms.png`); e `CoreTiming` (`18480`) ficou **`98,4%` executando** (`10,39 s` de `10,56 s`, `anexo-cv-31740-coretiming-18480.png`) — conferir se é spin de precisão do `HostTiming` consumindo 1 núcleo físico inteiro.
- **Plano fechado pós-Blocos 1–4 (Base como braço principal; Combo como experimento opt-in; meta imediata `1% low >= 25 FPS` e quedas `>40 ms` perto de zero):**
  1. **Etapa 1 (prioridade #1, `AGENTS.md` 1) — Fechar a divergência das listas (`094916`):** reproduzir a transição `80–100 s` em `824fb44e` vs `99a68c06` (`gpu_list_reads=verify`), isolar `4850e0a7` (`LW-2b`) vs validade do snapshot reaproveitado (`earlier_snapshot`), corrigir com teste + mutante no harness e exigir `0` divergências em Base, Combo e Bananza. Controle conservador: `gpu_written_lists=cut,gpu_list_reads=entry`.
  2. **Etapa 2 — Fixar a Base e medir Combo e `keep` com variáveis separadas:** no mesmo build (pós-Etapa 1), alternar `off → on → on → off` de `render_thread` (`pin`, `uniform_stream_reuse=off`, `macro_query_reads=exact`), depois `exact → stale` (só se Combo competir), e `uniform_stream_reuse=off → keep` na Base+`pin` isoladamente.
  3. **Etapa 3 — Eliminar a paralisação de `9,26 ms/f` em `WaitSubmittedListCopyTick` e reduzir a espera `F ↔ E`:** atacar a espera síncrona de `MasterSemaphore::Wait` no snapshot de listas (desacoplar da fila do frame inteiro / avaliar indireção estilo `Nx2ListIndirect` ou cópia fora do lock/dreno) e só então medir quanto resta de espera `F ↔ E` nos acquires (mantendo o acquire no dono atual `Puller` + `Scheduler::ResumePending`, **descartando** `AcquireEqual` bloqueante no anel de `E`).
  4. **Etapa 4 — Cortar trabalho comum do draw na Base (`SimpleStorageSpec` `7,80 ms` + `SimpleVertexFragmentSpec` `3,01 ms` + `KeplerCompute` `2,77 ms`):** comparar com `xFritchx` (`ONEF=0/1`) e exigir piso `>= 3 ms/quadro` demonstrados. `PD2-COMPUTE` só abre se captura temporal mostrar `E` atrasando o quadro com `R` folgada no mesmo intervalo.

### 32.116 SP: pipeline sem parada global — rascunho de desenho (sessão de revisão "Vetor", 2026-11-22; sobre `976d487b`)

Rascunho para a rodada única de revisão; o planejador fecha. Classe **contrato**. A evidência e as discordâncias com as
leituras anteriores estão em `PlanoCompartilhado.md`, seção "Vetor"; aqui fica só o que o desenho precisa.

**Problema (medido, uma partida por braço).** Na Base o quadro é o trabalho do E mais a fome do E: 24 a 27 ms mais 9 a
12 ms num quadro de ~36,5 ms (perfil `095547`). A fome não se moveu em três marcos (8,9 → 10,9 → 8,2 ms por quadro com
stats em `970b780`, `824fb44`, `99a68c0`), embora os drenos tenham caído dez vezes. No Combo, ~17 ms do quadro de 39,5
ms são estágios que não se sobrepõem, e o maior estágio é o E com ~22,3 ms (perfil `100521`). O Fritchii v6.2 roda F
16,2 / E 16,7 / R 16,6 ms ao mesmo tempo, num quadro de 18,7 ms.

**Duas grandezas de saída, por build:** **fome do E** (ms por quadro em que o E não tem o que fazer ou espera a GPU) e
**maior estágio** (ms de trabalho por quadro do estágio mais carregado). Conta: trabalho do estágio = uso da thread no
perfil sem stats × quadro × (1 − parcela de giro), com giro em `GpuSplit::WaitForPosition` e `WaitListCutSlow` (F),
`BackLoopImpl` próprio e `Channel<64>::Park` (E, limite superior) e `Channel<64>::Loop` próprio (R). Com stats, a fome é
a linha `Back thread: idle`. Proposta mecânica ao planejador: o `tools/perf-report --summary` imprimir as duas.

**Regras (o que o desenho fechado tem de manter):**

1. **Uma espera nomeia o que precisa:** uma posição do anel do E, um tíquete de entrega ou um tick de cópia. No caminho
   do acquire deixam de existir o `GpuSplit::Drain` total (que hoje também espera o R, `RenderThread::WaitForRenderAtDrain`)
   e o `WaitPendingFences(true)`.
2. **Quem responde o acquire é quem executa os releases:** o E, na ordem do anel. A Frente só segue sem perguntar quando
   prova (nota de release na fila que satisfaz; `gequal` já publicado), como hoje.
3. **Um release não fica visível à CPU do jogo antes dos downloads gravados antes dele.**
4. **A Frente não lê palavra que a GPU ainda vai produzir:** a trás consome a referência, ou o canal suspende até o tick.
5. Nada por jogo. Cada relaxamento é política com contador, modo no log e exato selecionável (`AGENTS.md` 4).

#### Etapa 0 — rodada sem código (build `99a68c0`)

Ocarina, save da sacada, 60 s parado, fechar pelo menu (`measurement.md` 1). **Os controles são as partidas já
arquivadas do mesmo build** (usuário, 2026-11-22: não se repete o que já existe): Base `095412` (37,6 ms) e Combo
`095246` (41,9 ms). Cada partida nova usa o perfil exato do seu controle mais uma variável. Como controle e teto são de
dias diferentes, diferença abaixo de ~1,5 ms por quadro não decide. O texto da coluna "Perfil" é o que se cola no
`Custom:` do `vibeden.ps1`.

| # | Partida | Perfil | Decide |
| --- | --- | --- | --- |
| 1 | Base sem listas (a folhagem some: só teto) | `EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin,gpu_written_lists=off` | teto do item 1C; abaixo de 1,5 ms por quadro contra `095412`, 1C vai para o fim |
| 2 | Combo sem listas | `EDEN_BACK_THREAD_STATS=2;EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,uniform_stream_reuse=keep-verify,gpu_written_lists=off` | teto do item 1C no Combo, contra `095246` |
| 3 | Base sem gravar draws (imagem errada de propósito) | `EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin,diag_skip=draws` | quanto do trabalho do E é gravar draw; dimensiona a camada 2 |
| 4 | Base sem draws nem dispatches | `EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin,diag_skip=draws-dispatches` | piso do E sem draw e sem compute |
| 5 | Opcional: Base numa thread só | `EDEN_GPU_SPLIT=0;EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin` | o modelo prevê 41 a 45 ms com stats; até 38 ms quer dizer que a divisão F/E não rende nada hoje e o teto da camada 1 é maior do que o estimado |
| 6 | Opcional: Base andando (um trajeto fixo de ~60 s) | `EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin` | a fome do E e o quadro fora da sacada parada |

O `diag_skip` zera as queries e o jogo corta ~1/3 dos draws (`env-switches.md`): as partidas 3 e 4 são teto, não
previsão. Já medido e reaproveitado: `native_acquire_fences=idle` rende 3,5 ms na Base e ~5 ms no Combo, com a imagem
errada (`PlanoCompartilhado.md`, Auditor Extra 4): é o teto do item 1A.

#### Camada 1 — ninguém para o mundo (saída: fome do E até 2 ms por quadro)

**1A. Entrega ordenada (política nova `release_delivery=ordered|ordered-buffers|at-once`; padrão `at-once` até a medida).**

- **Problema (verificado).** Com fences não atrasados, `FenceManager::SignalFenceCoalesced` roda o release na hora
  (`fence_manager.h:100-115`), antes de a GPU do host executar o trabalho que ele sucede e antes de os downloads gravados
  antes pousarem. Quem entrega esses downloads a tempo, neste jogo, é a espera forçada do acquire não atendido
  (`ForceFencesForAcquire`, `puller.cpp:261-278`): 189 vezes/s, 130 ms/s com F e E parados (`095412`), e 0 acquires
  satisfeitos por ela. Fence sem download já é stub; a espera custa porque o fence da cauda é quase sempre real
  (`ShouldFlush()` inclui o cache de queries).
- **Referência.** No Lichii o release marcado como fence nunca roda na hora: entra na fila do fence e roda depois do
  `PopAsyncFlushes` dele (`xLichx` `1d471c6`, `query_cache/query_cache.h:399-402`, `fence_manager.h:88-97`; o comentário
  de lá diz que, rodando na hora, o Ocarina lê um report errado). Não seguimos igual em dois pontos: lá todo release
  marcado espera o seu fence, aqui só quando há entrega pendente antes dele; e lá o acquire espera o pouso, aqui o
  fluxo do canal segue pela ordem da trás e só a CPU do jogo espera o pouso (regra 4 cobre o resto).
- **Mecanismo.**
  1. O gerente de fences mantém `deliveries_pending`: downloads de buffer e de textura e resultados de query já
     comitados num fence da fila e ainda não entregues, mais os ainda não comitados. É o que a espera forçada cobre
     hoje. O modo `ordered-buffers` deixa as queries de fora (experimento: mais barato, pode ler report velho).
  2. Release visível ao jogo com `deliveries_pending == 0`: roda na hora, como hoje.
  3. Com entrega pendente: a escrita na memória do jogo entra em `uncommitted_operations` pelo caminho que já existe
     (`SignalFenceCoalescedDeferred`) e pousa depois do `PopAsyncFlushes` do fence que a leva. Nenhum submit a mais por
     release.
  4. A publicação para o canal (`PublishedWords::Publish`) e o teste de latch (1B) continuam **na execução**, na thread
     de trás, que segue sendo o único escritor: a ordem dos comandos na trás já garante o fluxo do canal; o pouso
     adiado só atrasa o que a CPU do jogo vê. A sonda do E (1B) usa o valor executado da palavra enquanto o pouso está
     pendente.
  5. Canal suspenso numa palavra com pouso pendente: a Frente pede o fence (entrada no anel, sem esperar), para a
     latência não depender do temporizador de 4 ms da coalescência.
  6. Com `ordered`, o acquire não força: `native_acquire_fences` fica sem efeito e o log diz isso.
- **Não muda:** os modos de fence atrasado (High, Balanced, Accurate); `native_acquire_fences=force|quiet|idle` com
  `release_delivery=at-once`; a ordem das operações dentro de um fence.
- **Contadores:** releases na hora e adiados por segundo; latência do pouso (média e máxima); esperas forçadas no
  acquire (0 em `ordered`).
- **Testes:** casos no `query-publication-harness` e no harness do gerente de fences (os de QC-1): release com download
  comitado antes pousa depois dele; sem entrega pendente roda na hora; a mutação "roda na hora sempre" derruba o
  primeiro. `policy-harness` para os modos.
- **A fechar no desenho fechado:** a lista de quem hoje depende da espera forçada sem dizer. Conhecidos: a leitura de
  report pela macro `0x142` na trás (política `macro_query_reads`), as listas escritas pela GPU (corte) e as leituras
  da CPU do jogo (flush reativo). Cada um precisa da sua espera nomeada (regra 1) antes de a forçada sair.
- **Previsto:** Base −2,0 a −3,5 ms por quadro; Combo −3 a −5 ms. **Derruba:** o brilho ou a folhagem do Ocarina
  mudarem em `ordered` (roteiro do `speed-round.md` V1.5), ou menos de 1,5 ms na Base.
- **Risco declarado:** a CPU do jogo passa a ver o release adiado só no pouso. Se a latência média do pouso vezes os
  adiados por quadro passar de ~2 ms, quem limita vira o jogo esperando e o ganho some; os dois contadores dizem isso
  na primeira partida.

**1B. Acquire respondido pelo E, com latch (política `acquire_answer` ganha `ordered`; `noted`, `drain` e `verify` ficam).**

- **Problema (verificado e medido).** O que a Frente não prova, drena: 1.970 acquires novos/s e 1.215 polls/s em
  `095412`, e 91% dos novos estão prontos logo depois do dreno, porque o release já estava na fila do E.
  `met by a queued release` é 0/s: a Frente só anota release do puller e de QMD inline sem dependência; os que o jogo
  espera saem do escalonador de QMD, na trás. O poll de `AcquireEqual` drena sempre (`acquire_answer.h`, `OnPoll`),
  por causa do contador que passa de N a N+1 (`Lote1-B1`). No Combo cada dreno para também o R.
- **Referência.** Fritchii `c36d853`: palavra não satisfeita suspende o canal sem dreno (`engines/puller.cpp:2569-2572`),
  o `ReleaseFences` vai adiado na fila da trás (`:1770-1781`), e `Nx2SemaphoreWaiters::OnWrite` acende o latch na
  escrita (`nx2.h:634-650`). Não seguimos a leitura direta da palavra na Frente (C3-B1: corrida de dados com a trás e
  com a CPU do jogo) nem a válvula de 1 ms.
- **Mecanismo.**
  1. Acquire novo que a Frente prova: segue, como em `noted`.
  2. Senão a Frente registra um waiter `{canal, palavra de dispositivo, operação, alvo}` (tabela fixa, atômicos; função
     pura em `acquire_answer.h`) e envia ao anel uma entrada de sonda. Não chama `Drain`, não usa o rasterizador, não
     espera fence.
  3. O E, ao chegar na sonda, lê a palavra como `ReadNativeSemaphoreWord` lê hoje depois do dreno (ou o valor executado
     com pouso pendente, 1A) e, se satisfaz, acende o latch do waiter e acorda a Frente. Se não, o waiter fica armado.
  4. Toda escrita da trás numa palavra de semáforo (os pontos que hoje chamam `PublishedWords::Publish`) testa os
     waiters armados e acende o latch no ato. Isso fecha o N a N+1 do `Lote1-B1` sem dreno por poll e sem válvula.
  5. Release pela CPU do jogo: com canal suspenso, a Frente reenvia a sonda a cada volta do escalonador, no máximo uma
     a cada 100 µs por canal (entrada barata, sem espera). Nenhuma leitura de memória na Frente.
  6. `Scheduler::ResumePending` olha só os latches; `Puller::CanResumeNativeAcquire` deixa de drenar.
  7. Dois modos, para separar risco: **`ordered`** mantém a ordem de hoje (a Frente espera a posição da sonda só no E
     antes de atender outro canal; o `GpuSplit::WaitUntil` de hoje também espera o R, e o desenho fechado separa as
     duas esperas); **`ordered-async`** deixa a Frente atender os outros canais enquanto a sonda não volta
     (experimento declarado; muda a intercalação entre canais).
- **Dono e thread:** a tabela de waiters é escrita pela Frente (registro, remoção) e pela trás (latch); o E nunca
  espera por um acquire, só marca. A suspensão por canal no Puller e a retomada pelo `Scheduler` não mudam.
- **Alarme:** waiter armado há mais de 2 s cuja palavra satisfaz na sonda seguinte vira erro no log com canal e
  palavra (nada falha em silêncio), e a retomada acontece por essa sonda.
- **Testes:** casos puros da tabela (registro, latch na escrita exata, N a N+1 entre duas sondas, remoção);
  `acquire_answer=verify` estendido compara a resposta da sonda com a do dreno; mutações: latch só na sonda (perde o
  N a N+1), sonda sem reenvio (trava em release da CPU).
- **Previsto:** Base −1 a −2 ms por quadro (as secas, até 2,3 ms com stats, e a retomada no release em vez do fim da
  fila). Combo: sem previsão; o teto são os ~17 ms sem sobreposição, e a medida de saída é a sobreposição depois do
  item. **Derruba:** canal preso; `verify` com resposta diferente; fome do E acima de 5 ms por quadro depois de 1A e 1B.

**1C. Listas sem leitura de volta** (porte de `xLichx` `nx2_list_indirect.h` e, para a contagem de draw de macro 3D, de
`xFritchx` `nx2_indirect_grid.h`). Só abre com o teto de 0.1 em 1,5 ms por quadro ou mais. A Frente carrega marcadores
no lugar das palavras que a GPU produziu, a trás copia as palavras para um slot no host no lugar da lista e despacha
indireto; qualquer outro uso concretiza (lê de volta, como hoje). Tira do caminho o corte, o
`WaitSubmittedListCopyTick`, o `Finish` da trás por lista e a classe de divergência de `094916`. Classe contrato, com
desenho próprio depois da medida; até lá vale a Etapa 1 do `32.115` para a correção.

**1D. Escalonador de QMD também na Frente** (porte de `xLichx` `front_qmd.h`). Condicional: só se, depois de 1A e 1B, a
Frente passar mais de 15% do tempo esperando sondas com o E ocupado **e** a camada 2 já tiver baixado o E (na Base a
espera da Frente pelo E não custa quadro). Retoma a previsão retirada em 30.7 com o mecanismo que faltava: a tabela
própria do escalonador, não regra por caso.

#### Camada 2 — três estágios equilibrados (saída: maior estágio até 17 ms)

Só começa com a camada 1 medida no Combo, porque hoje o corte não aparece: o E do Combo trabalha ~22,3 ms contra ~24 a
27 ms na Base, e o R acrescenta ~10,8 ms.

- **2A (medida).** Perfil sem stats do Combo depois da camada 1: trabalho de F, E e R e a sobreposição.
- **2B (o corte).** Referência: o "one follower" do Fritchii (`one_follower.h`): o E aplica registradores, escreve a
  memória do jogo, preenche os buffers do draw e acha o pipeline; o R mantém uma visão própria dos registradores por
  deltas (`SpanDelta`) e roda o `Draw` inteiro. Aqui o caminho de postar o draw ainda custa ao E 39,7% das amostras
  dele em `100521` (`TryPostDraw`, inclusivo; ~10,8 ms por quadro), com `SimpleStorageSpec` (13,0%),
  `SimpleVertexFragmentSpec` (8,2%), `CaptureHandles` (5,6%), `RenderViewState::Fill` (5,1%) e `CurrentGraphicsPipeline`
  (2,5%) entre os maiores. O desenho fechado decide item a item o que passa ao R, com o mapa do que cada um lê do E que
  o pacote não leva. Meta: E do Combo em até 17 ms (tirar ~5,5 ms dos ~10,8).
- **2C (emprestados viram postados).** Clear, dispatch, query e fence, na ordem do custo medido em 2A; o Fritchii posta
  o fence (`FRITCHII_ONEF_POST_FENCE`) e empresta o resto.
- **Previsto:** quadro de 18 a 22 ms. **Derruba:** E do Combo acima de 20 ms depois de 2B.

#### Camada 3 — não iniciar antes das duas

VulkanWorker serial (52 submits por quadro, 30% ocupado); custo da Frente (`Maxwell3D::FrontWrite` é ~19% dela);
PGO do MSVC e `clang-cl`, que valem para os três estágios e medem melhor depois do corte.

#### Ordem, portões e o que sai da fila

| Passo | Entra quando | Sai quando |
| --- | --- | --- |
| Etapa 0 | já | tetos anotados aqui, com "previsto X, medido Y" |
| 1A | já (teto medido de 3,5 ms) | imagem igual e ganho medido; padrão no `dev` |
| 1B | já, em commits próprios; pode ir no mesmo build de 1A, com políticas separadas | `verify` limpo; fome do E medida |
| 1C | teto de 0.1 em 1,5 ms ou mais | zero leituras de volta na sacada; Bananza certo |
| 2A a 2C | camada 1 medida no Combo | maior estágio até 17 ms |

Proposta do que sai da fila (o planejador decide no fechamento): `C3-Latch` com válvula (vira 1B, sem a válvula);
`NAF-deliver` como "esperar menos no acquire" (vira 1A, sem espera); a Etapa 3 do `32.115` (a espera de 9,26 ms é do
Combo e passa a ser tratada por 1A, 1B e 1C). `TC-M2`, `BC-U3` e PGO continuam válidos, mas movem só o maior estágio
da Base e ficam para depois da camada 1.

**Pare se:** 1A em `ordered` mudar a imagem; 1B exigir que o E espere por um acquire; a fome do E cair para
até 2 ms e o quadro da Base não descer de 33 ms (o modelo "quadro = trabalho do E + fome do E" cai, e a retirada vai
para `PlanoCompartilhado.md`).

### 32.117 Parecer do desenho SP (32.116) sobre `11bf501d` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: SP-B1 a SP-B4. Etapa 0 tem utilidade independente. Camada 2 aprovada
como direção, com desenho próprio depois da medida.

- **[B] SP-B1 — 1A precisa ordenar releases entre si e dar um valor coerente às operações dependentes.**
  `SignalFenceCoalescedDeferred` põe a operação em `uncommitted_operations`; a thread de fences roda as
  operações depois de `PopAsyncFlushes` (`fence_manager.h:124–132,338–357`). Se a contagem cobre só
  downloads e resultados, D pode terminar enquanto o release L1 segue sem fence própria. L2 vê zero, escreve na
  hora, e L1 pousa por último. Para QMD add há outra quebra: a operação lê e soma a palavra da RAM no callback
  (`kepler_compute.cpp:193–215`), então separar execução e pouso exige a base da soma e a ordem contra resets
  e escritas da CPU, além do payload. `PublishedWords` hoje publica o que **pousou**, via escopo TLS, e o
  consumidor `Decide` usa essa prova. **Fecha quando:** o ponto de execução e o de entrega têm identidade
  e ordem definidas, o caminho imediato considera releases anteriores ainda pendentes (incluindo callback em
  curso), a prova rápida conserva seu significado, e o desenho dá uma rota exata para add e produtores
  excluídos. Testar D → L1 → L2 na mesma palavra e set → add com pouso atrasado. Declarar como 1A funciona
  sozinha com `acquire_answer=noted|drain` antes de 1B e quais combinações de políticas são efetivas.

- **[B] SP-B2 — a posição do E prova só consumo do anel.** A leitura atual da palavra chama
  `MustFlushRegion` e às vezes `FlushRegion` (`puller.cpp:43–57`); ambos passam por
  `CatchUpRender` em Vulkan, e o segundo baixa a faixa (`vk_rasterizer.cpp:3283–3315,3381–3390`).
  Copiá-la para E importaria a espera de R; ler RAM diretamente pode devolver o valor velho. O caminho atual
  também lê o shim de syncpoint via host1x (`memory_manager.cpp:331–345`), admite MASK
  (`native_semaphore.h:15–22`) e pode reler a palavra após `ReleaseFences(true)`. Um zero de
  `ready after releasing fences` em `095412` vale para aquela partida. **Fecha quando:** matriz por
  fonte — CPU, buffer escrito pela GPU, query/release de fence, shim e palavra remapeada — dá versão/posição,
  dono e fallback exato para cada op (incluindo MASK). Tratar leitura concorrente com CPU e fencing, binding
  de canal/espaço, geração e faixa inválida. O `verify` compara no mesmo corte ou marca amostras de cortes
  diferentes, com caso em que um produtor posterior escreve entre sonda e dreno.

- **[B] SP-B3 — posição da sonda inicial não preserva ordem nem garante progresso de waiters.**
  `ResumeReadyNativeChannels` intercala testar B com despachar A, e a checagem exata de B drena o que
  A acabou de enviar (`native_semaphore.h:30–43`, `scheduler.cpp:55–66`, `puller.cpp:428–434`).
  Na sonda com esse helper, A zera uma palavra de B latched em 1: a checagem por turno despacha A;
  o latch antigo despacha A e B. Além disso, `PublishScope` é TLS e o callback de fence normalmente fica
  fora dele (`acquire_answer.h:322–375`); igualdade transitória escrita por fence ou CPU pode passar
  entre sondas. A Frente hoje dorme 1 ms com canal pendente (`gpu_thread.cpp:51–69`); limitar sondas a
  100 µs não cria um acordar, e o ramo idle que envia `OnGpuThreadIdle` é outro. **Fecha quando:**
  definir versão do latch por suspensão, registro antes/publicação simultânea, cancelamento em reset/remap/
  teardown, saturação da tabela/anel, acordar sem perder evento e progresso da entrega com todos os canais
  suspensos. `ordered` tem de preservar a decisão no turno de cada canal ou explicitar a mudança como
  experimento com exato selecionável. Cobrir A/B, N → N+1 na CPU e na fence, e publicação com a Frente dormindo.

- **[B] SP-B4 — falta contrato de visibilidade para os consumidores que seguem o acquire.** Inventário mínimo:
  (a) entrada **e sufixo de GPFIFO retomado**, incluindo argumentos de macro/inline já no span
  (`DmaPusher::Step`, `dma_pusher.cpp:192–241,331–346,737–755`); (b) `ReadMacroMemory` e o hit do MD, com
  seu escopo de flush/stale (`maxwell_3d.cpp:367–375,1320–1351`); (c) os consumidores fora da Frente,
  em especial leitura/adição de QMD e a leitura reativa da CPU, cuja requisição aplica escritas retidas antes
  do download (`kepler_compute.cpp:173–206`, `gpu.cpp:406–423`). `NoteQueuedRelease` já estende
  `cut_target`, mas não muda a época do snapshot (`gpu_split.h:212–218`); esperar o E não entrega bytes de
  GPU/host. **Fecha quando:** para cada caminho que perde a espera anterior, especificar a versão consumida,
  o tíquete/flush preciso ou o fallback, mais invalidação por CPU, GPU e remap. Provar que 1A/1B podem
  rodar antes de 1C com o corte exato e sem reusar snapshot de antes da dependência. Testar acquire no
  meio da entrada com sufixo alterado, macro e CPU leitora. O QMD inline da Frente usa registradores,
  não é hoje leitor de descritor na RAM (`kepler_compute.cpp:559–575`).

- **[D] SP-D1 — medir esperas em E separadas da falta de entrada.** `Back thread: idle` vem do laço
  sem comando (`gpu_split.cpp:646–682`); uma sonda que espera R/GPU dentro de uma entrada pode reduzir
  idle só por deslocar a espera. Medir por quadro falta de entrada, espera interna e trabalho útil,
  com custo de sondas/pacotes e cauda. Na Etapa 0, usar os controles arquivados `095412` e `095246`
  como triagem de tetos, com a ressalva de dias diferentes da 32.116. Em camada 2, validar a propriedade
  dos recursos e a versão dos
  registradores por pacote antes de migrar cada trecho; manter as guardas de `critical-path-study.md` 7.
  Os ~17 ms sem sobreposição são teto de investigação, sujeitos à medição após a camada 1.

**Rodou** leitura do código e do log `095412`, e uma sonda C++ de dois canais com o helper de retomada real.
**Não rodou** a Etapa 0, harnesses de uma implementação ainda inexistente ou sessões com os forks.

### 32.118 Parecer de desempenho do desenho SP, complemento de 32.117 (revisor, 2026-11-22)

O SP mira dois gargalos distintos: espera em série entre estágios e trabalho demais no estágio E.
Os dois precisam cair. A sacada parada sustenta a investigação; o ganho precisa aparecer no trecho jogado.

- **[D] SP-D2 — 1A tem a evidência mais forte.** Com `idle`, o quadro caiu 36,1 → 32,6 ms na Base e
  39,6 → 34,1–34,7 ms no Combo, com brilho errado (uma partida por braço, em horários diferentes).
  Usar esse teto para priorizar 1A, sem somá-lo aos tempos de dreno. Medir o modo correto contra o legado,
  do release até a entrega e o present. Menos espera em F com mais espera em E, R ou na CPU do jogo
  pode anular o ganho. Julgar por quadro e cauda com imagem igual. [Rodada e ressalvas](../PlanoCompartilhado.md)
- **[D] SP-D3 — 1B, 1C e 1D pedem evidências próprias.** Em `095412`, F passa ~16,1 ms/quadro em drenos,
  e E aproveita parte desse tempo para trabalhar. Os ~2,3 ms/quadro de secas curtas são o teto de **todas**
  elas; reservar uma fração para 1B e medir o custo das sondas e os submits com 1A já ativo. Para 1C, decidir
  com Etapa 0 e depois conferir as leituras de volta que restam. O evento de 9,26 ms prova uma pausa longa,
  com frequência por quadro ainda desconhecida. Para 1D, 15% de espera de F com E ocupado é triagem;
  só justifica o porte se atrasar o próximo trabalho de E ou o present.
- **[D] SP-D4 — 2B é necessário para a meta alta e tem pouca margem.** Base sem stats dá ~24–27 ms de E,
  equivalentes a 37–42 FPS mesmo com fome zero, antes de outros custos. No Combo `100521`, o inclusivo
  de `TryPostDraw` é 39,72% de 27,2 ms de CPU amostrada em E (~10,8 ms/quadro); inclui trabalho que
  precisa ser mantido em um dos estágios. Se 5,5 ms só mudarem de dono, E cai de ~22,3 para ~16,8 e
  R sobe de ~10,8 para ~16,3 ms, sobrando ~0,7 ms até a meta de 17 em R, antes de novos custos.
  17 ms já excedem os 16,7 ms de um quadro a 60 FPS. Medir 2A cedo, inclusive na Base, sem antecipar
  o porte: escolher 2B pela redução do maior estágio e pela sobreposição antes do present. O maior
  estágio pode passar a ser R ou o worker do Vulkan.
- **Critério da revisão.** Atribuir ganho por braço na mesma build, primeiro 1A isolado, depois 1B incremental.
  Conferir média, 1% low e quadros acima de 40 ms sem stats; usar stats e traços para separar trabalho útil,
  falta de entrada e espera interna em F/E/R. Repetir em trajeto fixo antes de generalizar da sacada.
  Se os contadores melhorarem e o quadro/cauda ficarem no mesmo patamar, localizar o bloqueio seguinte
  antes de abrir outra rodada de otimizações no mesmo estágio.

**Rodou** releitura dos dois perfis sem stats e do relatório de `095412`. Etapa 0 e A/B estão pendentes.
### 32.119 Leitura da Etapa 0 e delta do desenho SP: resposta aos pareceres 32.117 e 32.118 (planejador, 2026-11-22; sobre `2e769235`)

#### 1. Etapa 0: previsto e medido

Ocarina na sacada, `99a68c0`, stats `medium`, uma partida por braço, todas de 2026-11-22; números do `perf_report`
(ms por quadro). Pasta: `logs/2026-11-22-etapa0-99a68c0/`; controles em `logs/2026-11-22-blocos1-4-99a68c0/`.

| Partida | Quadro | Draws/quadro | E ocupado | E sem trabalho | F esperando o E |
| --- | ---: | ---: | ---: | ---: | ---: |
| `095412` Base, controle | 37,5 | 2.882 | 29,2 | 8,2 | 16,1 |
| `164805` Base sem listas | 34,4 | 2.771 | 27,7 | 6,7 | 16,0 |
| `165110` Base, `diag_skip=draws` | 26,9 | 2.089 | 14,9 | 12,1 | 3,5 |
| `165313` Base, `diag_skip=draws-dispatches` | 18,6 | 2.104 | 11,8 | 6,8 | 1,2 |
| `165445` Base, `EDEN_GPU_SPLIT=0` | 50,2 | — | — | — | — |
| `095246` Combo, controle | 42,4 | — | 31,4 | 11,0 | 17,1 |
| `164933` Combo sem listas | 44,5 | — | 38,2 | 6,3 | 26,2 |

- **Listas (teto de 1C): −3,1 ms, dos quais ~1,1 ms são 111 draws a menos.** O teto real fica perto de 2 ms: passa o
  portão de 1,5 ms por pouco e 1C fica atrás dos outros.
- **Combo sem listas piorou (+2,1 ms; E ocupado +6,8 ms).** Não serve de teto; a causa não foi investigada.
- **Sem gravar draws o E cai para 14,9 ms e o quadro para em 26,9 ms**, porque a fome sobe para 12,1 ms: o limite passa
  a ser a Frente (`front otherwise busy` 86,4%), com `releasing fences` em 164 ms/s (4,4 ms por quadro), o corte de
  lista em 47 ms/s e o `Finish` do E em 59 ms/s. É o teto da camada 2 sozinha: −10,6 ms.
- **Sem draws nem dispatches: 18,6 ms (53,8 FPS), com a Frente ocupada 88,7%.** O piso de hoje é a Frente. As idas e
  voltas à GPU que os dispatches causam custam 8,3 ms por quadro (26,9 → 18,6): é o teto da camada 1 depois da 2.
- **`EDEN_GPU_SPLIT=0`: previsto 41 a 45 ms, medido 50,2 ms.** A divisão F/E rende 12,7 ms hoje. O modelo subestimou
  o estágio da Frente: ~13 ms é o trabalho dela; com as esperas o estágio tem 18,6 a 21 ms.
- **`165700`, Base andando:** trecho com 28,8 FPS de média, 329 quadros acima de 40 ms por minuto, `1% low` 8,2 FPS; a
  memória de vídeo vai de 5,4 a 10,7 GB em 68 s (`gpu-contract-inventory.md` 7.10.38).

Escada medida: 37,5 ms hoje → 26,9 ms com o E sem gravar draw → 18,6 ms sem ida e volta à GPU → abaixo disso só
cortando a Frente. O `diag_skip` zera as queries e corta ~27% dos draws: são tetos, não previsões.

#### 2. Decisão dos bloqueios do 32.117

Os quatro procedem; não há contra-evidência.

- **SP-B1** (ordem entre releases, base do QMD add, significado de `PublishedWords`): 1A separa execução e pouso sem
  dar identidade nem ordem aos dois. **1A fica `parado`**; retoma com o que o "Fecha quando" do SP-B1 pede.
- **SP-B2** (a sonda no E não lê o que o dreno lê) e **SP-B3** (ordem entre canais, latch, acordar): **1B fica
  `parado`**; retoma com a matriz por fonte e o contrato do latch.
- **SP-B4** (visibilidade dos consumidores): vale inteiro para 1A e 1B. No passo novo vira a relaxação declarada da
  seção 3, restrita aos outros canais.
- **SP-D1:** incorporada. O passo novo conta por quadro, em separado, falta de entrada do E, espera interna do E e
  trabalho.
- **SP-D2** (o teto do `idle` prioriza 1A; a espera pode só mudar de dono): incorporada. O SP-T é julgado por quadro
  e cauda sem stats, com imagem igual, e os contadores dele separam a espera da Frente, a espera interna do E e a
  latência da entrega.
- **SP-D3** (1B, 1C e 1D pedem evidência própria): incorporada. 1B `parado`; 1C tem teto medido de ~2 ms (seção 1) e
  fica atrás; 1D segue condicional.
- **SP-D4** (2B necessária e com pouca margem; medir 2A cedo, também na Base; o maior estágio pode virar o R ou o
  worker): incorporada. A camada 2 ganha desenho próprio que começa pela medida. A Etapa 0 já dá dois números: o E
  sem gravar draw (14,9 ms) e o piso da Frente (18,6 ms). Com esse piso, a meta de 17 ms por estágio vale 45 a 55
  FPS; 60 pede cortar a Frente.
- **Critério da revisão** (ganho por braço na mesma build; média, `1% low` e quadros acima de 40 ms sem stats; trajeto
  fixo): adotado como critério de saída do SP-T.

#### 3. SP-T: a espera forçada vira tíquete (`native_acquire_fences=ticket`; mitigação declarada; classe contrato)

- **Problema (medido).** Em `095412` a espera forçada do acquire custa 130 ms/s com F e E parados e nunca satisfaz o
  acquire (`ready after releasing fences 0/s`): a palavra dos polls não atendidos é publicada por report 3D
  (1.123/s), então o release ainda depende de a Frente enviar mais comandos. A espera serve só para entregar. O teto
  é o do `idle`: 3,5 ms na Base e ~5 ms no Combo; o `idle` quebra o brilho porque retoma o canal sem entrega nenhuma.
- **Mecanismo.**
  1. No acquire não atendido depois do dreno (o sítio do `force`), a Frente cria o mesmo fence que
     `FenceManager::WaitPendingFences(true)` cria hoje (`SignalFence(func, true)`), mas não espera por ele. A
     operação desse fence grava um número de entrega (atômico, só cresce) e sinaliza um evento da Frente. O número
     pedido é o **tíquete** da suspensão.
  2. O canal suspende com o tíquete. Os polls seguem como hoje (dreno e leitura da palavra), nos mesmos pontos.
  3. Poll com a palavra atendida e o tíquete entregue: retoma, como hoje.
  4. Poll com a palavra atendida e o tíquete pendente: a Frente espera o tíquete ali, bloqueada como no `force`, só
     pelo que falta, e retoma. A ordem entre canais é a do `force`.
  5. O `sleep_for` de 1 ms da Frente com canal suspenso (`gpu_thread.cpp`, laço do `ThreadManager`) vira espera do
     evento com o mesmo teto; a entrega e uma submissão nova acordam.
- **Igual ao `force`:** o canal suspenso só continua depois de entregue tudo o que o gerente de fences segurava no
  acquire; a ordem de retomada; releases, `PublishedWords`, `acquire_answer`, QMD add e a leitura da palavra não mudam.
- **O que relaxa (`planner.md` 5).** Com o tíquete pendente, a Frente processa os outros canais e as submissões novas:
  os comandos deles deixam de esperar a entrega que o `force` impunha de passagem. Exato selecionável: `force`. Modo
  no log; contadores abaixo. Juiz: a imagem (brilho do `speed-round.md` V1.5, folhagem) e `gpu_list_reads=verify`.
  O que derrubaria: um consumidor de outro canal que dependia dessa entrega sem dizer.
- **Dono e thread.** O tíquete é da suspensão (thread da Frente). O número de entrega é escrito pela thread de fences
  e lido pela Frente. Reset do canal, parada do split e fim de sessão descartam o tíquete; sem gerente de fences ele
  conta como entregue.
- **Contadores.** Tíquetes por segundo; latência da entrega (média e máxima); polls com a palavra atendida e o tíquete
  pendente, e o tempo esperado neles; acordares por entrega; e as três parcelas do SP-D1.
- **Testes.** Casos puros em `native_acquire_fences.h` para o modo novo (ação no acquire e no poll), com a mutação
  "retoma sem tíquete" derrubada; no harness do gerente de fences, a operação do tíquete roda depois do
  `PopAsyncFlushes` do seu fence e de todos os anteriores; `policy-harness`.
- **Previsto:** Base −2,5 a −3,5 ms por quadro; Combo −3 a −5 ms. **Derruba:** brilho ou folhagem diferentes do
  `force`; menos de 1,5 ms na Base; divergência nova em `verify`.
- **Pare se:** o passo 4 acontecer em mais de 20% dos tíquetes (a palavra chega antes da entrega e o ganho some).

#### 4. Ordem depois da Etapa 0

1. **SP-T** (seção 3), ao revisor.
2. **Camada 2**, que deixa de esperar a camada 1: o teto dela é o maior (−10,6 ms). Desenho próprio, começando por que
   o E do Combo não cai (`TryPostDraw`, 39,7% das amostras do E em `100521`).
3. **1A e 1B** `parado`; **1C** atrás (teto de ~2 ms).
4. **Piso da Frente** (18,6 ms): vira item quando o quadro chegar perto de 22 ms.

### 32.120 Parecer do delta SP-T (32.119 §3) sobre `3043e75e` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: SP-T-B1 a SP-T-B3. A direção do tíquete vale para o gargalo medido.

- **[B] SP-T-B1 — Fixar o corte em que a palavra autoriza a retomada.** Em `force`, o acquire não atendido
  espera e relê a palavra na mesma chamada, antes de poder suspender (`puller.cpp:273–278,578–617`).
  No SP-T literal, a palavra pode satisfazer no poll, ser zerada por um callback ainda à frente do tíquete
  e o canal retomar pelo valor antigo. A sonda com `NativeSemaphoreWait::Matches` confirmou a mudança
  de resposta para Equal, Mask e Gequal. Há também acesso concorrente novo para esse prefixo:
  `ReadNativeSemaphoreWord` pode acabar em `TryRead` com `memcpy`, enquanto o callback pousa um report
  por `memcpy` (`puller.cpp:43–57`, `memory_manager.cpp:331–346`, `query_cache.h:253–267`).
  `noted` tem um retorno antecipado no poll e `DmaPusher::Step` revalida por `ResumeNativeAcquire`
  (`puller.cpp:406–418,472–486`, `dma_pusher.cpp:145`).
  **Fecha quando:** os dois caminhos de retomada conferem o mesmo tíquete e obtêm decisão válida após
  entrega, com leitura prévia somente onde há prova de segurança. Tratar o acquire satisfeito pela própria
  entrega, que hoje pode seguir sem passar pelo escalonador. Se o modo aceitar essa mudança de intercalação,
  declarar o alcance além dos outros canais e cobrir com comparação contra `force`. Testar sobrescrita antes
  da entrega, satisfação pelo próprio fence e retorno por `noted`.

- **[B] SP-T-B2 — Garantir que o tíquete alcance o ponto de entrega e que haja quem o complete.**
  `WaitPendingFences(true)` pode fechar o lote coalescido antes de inserir seu marcador e, no modo
  síncrono, chama `TryReleasePendingFences<true>` no próprio dono (`fence_manager.h:199–225,293–308`).
  OpenGL tem gerente, mas `HAS_ASYNC_CHECK=false`. Emitir um callback e esperar pela thread de fences ali
  pode parar o único consumidor. Em Vulkan, o marcador roda depois de `PopAsyncFlushes` e das operações
  anteriores, inclusive atrás de fences stub, pela fila FIFO (`:338–357`).
  **Fecha quando:** especificar o prefixo coberto, inclusive lote coalescido, e reutilizar a ordem ou
  demonstrar equivalência. Definir backend/configuração efetiva e fallback exato quando faltar consumidor.
  Publicar conclusão com visibilidade aos leitores, casar tíquete com geração/lifetime e acordar por
  entrega, comando ou parada sem perder a notificação entre testar e dormir. Conferir o produtor real
  `PushCommand` e `NotifyShutdown` (`gpu_thread.cpp:179–203`). Testar conclusão antecipada, dois canais,
  stub após fence real, parada/reinício e caminho sem consumidor assíncrono.

- **[B] SP-T-B3 — Completar a decisão da mitigação.** `quiet` é o padrão vigente
  (`env-switches.md`, `native_acquire_fences`). 32.119 indica `force`, log, contadores e condições de
  retirada, e deixa o padrão inicial do tíquete e sua justificativa em aberto. `planner.md` §5 exige
  essa decisão e sua linha em `plan.md` §4. **Fecha quando:** registrar o padrão/opt-in antes do A/B e
  o modo efetivo nas combinações suportadas. Conservar `force` selecionável.

- **[D] SP-T-D1 — O ganho depende de trabalho sobreposto à entrega.** O SP-T ataca a pausa de F que deixa E
  sem entrada. Em `095412` os 130 ms/s equivalem a ~4,9 ms por quadro de **tempo bruto** com stats.
  O teto observado de `idle` é de 3,5 ms na Base e ~5 ms no Combo, com brilho incorreto. Em
  `idle`, o código ainda libera fences sem forçar e pode forçar numa volta ociosa
  (`native_acquire_fences.h:44–78`); a hipótese é entrega tardia. O SP-T conserva o dreno, o custo de
  emitir o fence (Vulkan chama `scheduler.Flush`) e a espera quando o prefixo ainda é necessário.
  Os 20% contam incidência, não tempo: poucos tíquetes lentos podem dominar a cauda. Medir tempo de emissão,
  espera residual em F, espera interna de E, trabalho útil durante o intervalo, latência até o present e
  imagem. Usar `force` para equivalência, o padrão `quiet` para ganho líquido, e o trajeto fixo para
  1% low e quadros acima de 40 ms. Tratar a faixa prevista como hipótese até esse A/B. Os 26,9 e 18,6 ms
  de `diag_skip` vieram com draws e queries diferentes e ajudam a localizar o próximo limite; não somar
  esses ganhos ao teto do tíquete.

**Rodou** leitura do desenho, código e medições registradas, mais sonda C++ com três predicados do código real.
**Não rodou** a Etapa 0 já relatada, harnesses do SP-T ou A/B de uma implementação ainda inexistente.

### 32.121 Delta do SP-T: resposta ao parecer 32.120 (planejador, 2026-11-22; sobre `fa68e6f3`)

Os três bloqueios procedem. O passo fica menor: com o tíquete pendente nada lê a palavra, e a espera da entrega é
adiada em um despacho em vez de sair.

**SP-T-B1, o corte da decisão.** Substitui os passos 2 a 4 de 32.119 §3:

2. Canal suspenso com tíquete pendente: nenhum caminho lê a palavra nem decide. Os dois caminhos de retomada passam
   pela mesma função pura, que recebe o estado do tíquete: `Puller::CanResumeNativeAcquire` (o poll do escalonador,
   inclusive o retorno antecipado de `noted`) e `Puller::ResumeNativeAcquire` (a revalidação de `DmaPusher::Step`).
3. Num ponto de poll do canal com o tíquete pendente: (a) se a Frente não despachou nada desde a emissão, o poll não
   faz nada; (b) se já despachou, a Frente espera a entrega ali, bloqueada como no `force`, e só então faz o poll de
   hoje (dreno, leitura, decisão).
4. Volta ociosa: a Frente dorme no evento; a entrega acorda e o poll decide.

- **O que isso garante.** Toda decisão sai de uma leitura feita depois da entrega, como no `force`; a ordem das
  decisões nos pontos de poll é a do `force`; nenhuma leitura concorre com os callbacks à frente do tíquete. O ganho
  passa a ser o trabalho de F e E no primeiro despacho depois do acquire, sobreposto à entrega.
- **A diferença que sobra contra o `force`, declarada.** O acquire que a própria entrega satisfaria segue na mesma
  chamada no `force`; aqui o canal suspende e retoma no primeiro poll depois da entrega, que pode vir depois de um
  despacho de outro canal. Em `095412` são 0 de 189/s (`ready after releasing fences`). Alcance: o canal do acquire
  e o canal despachado nesse intervalo. Contador próprio: retomadas na primeira leitura depois da entrega.
- **Testes.** Palavra sobrescrita por callback antes da entrega (a decisão usa o valor de depois); satisfação pelo
  próprio fence; retorno por `noted` com tíquete pendente; mutação "decide antes da entrega" derrubada; sequência de
  retomadas igual à do `force` num roteiro de dois canais.

**SP-T-B2, o tíquete alcança a entrega e alguém o completa.**

- **Prefixo coberto:** o de `WaitPendingFences(true)`. A emissão reutiliza o mesmo código até o ponto da espera: fecha
  o lote coalescido como o `force` faz e insere o marcador com `SignalFence(func, true)`. Só a espera na `wait_cv` é
  trocada pela gravação do número de entrega. O marcador roda depois do `PopAsyncFlushes` e das operações de todos os
  fences anteriores, inclusive os stub, pela fila FIFO.
- **Sem thread de fences** (`can_async_check` falso, OpenGL): o modo efetivo é `force`, com o dono fazendo
  `TryReleasePendingFences<true>` como hoje. `ticket` só é efetivo em Vulkan, com o split ativo e canal nativo; o
  `[Policy]` diz o modo efetivo e o motivo.
- **Visibilidade e lifetime.** O número de entrega é atômico, gravado com `release` depois das operações e lido com
  `acquire`, o par que `fences_in_flight` já usa. O tíquete leva o número e a geração do gerente. Geração diferente,
  parada do split, reset do canal ou fim de sessão: conta como entregue e o canal volta ao poll normal.
- **Acordar.** Um evento de nível da thread da GPU (mutex, condição e flag), sinalizado pelo marcador, pelo
  `ThreadManager::PushCommand` depois do `EmplaceWait` e pelo pedido de parada. A Frente testa "fila não vazia,
  entrega alcançou o tíquete ou parada" e dorme com teto de 1 ms. Por ser de nível, um sinal entre o teste e o sono
  não se perde; o teto segue cobrindo o release pela CPU.
- **Testes.** Conclusão antes de a Frente dormir; dois canais com tíquete; stub depois de fence real; parada e
  reinício do split com tíquete pendente; backend sem consumidor assíncrono.

**SP-T-B3, a decisão da mitigação.** `ticket` entra como **opt-in**; o padrão segue `quiet` até o A/B. Onde o `quiet`
não força (nada a entregar), `ticket` não emite. `force` segue selecionável e é o exato. Combinações: Vulkan, split
ativo e canal nativo dão `ticket`; qualquer outra dá `force`, dito no log. A linha está em `plan.md` 4.

**SP-T-D1:** incorporada.

- **Contadores:** tempo de emissão (inclui o `Flush`); espera residual da Frente no passo 3b, em tempo e não só em
  incidência; espera interna do E; trabalho de F e de E entre a emissão e a entrega; latência da entrega.
- **A/B:** contra `force` para a equivalência (imagem e sequência de retomadas), contra `quiet` para o ganho, e o
  trajeto fixo para `1% low` e quadros acima de 40 ms.
- **Faixa prevista, agora hipótese:** −1 a −3 ms na Base. O teto de 3,5 ms era do `idle`, que não espera; aqui a
  espera só se sobrepõe a um despacho.
- **Pare se** (troca a incidência por tempo): a espera residual do passo 3b passar de 60% da latência da entrega.

### 32.122 Parecer do delta SP-T (32.121) sobre `aad4f0ec` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: SP-T-B1 e SP-T-B2. SP-T-B3 fechado pelo opt-in, padrão `quiet`,
exato `force` e modo efetivo por configuração em `plan.md` §4.

- **[B] SP-T-B1 — O tíquete de A só protege as retomadas de A.** O primeiro despacho pode executar
  um acquire novo de B sobre os mesmos bytes antes do callback do prefixo de A. Esse caminho drena E
  e lê a palavra em `ProcessSemaphoreTriggerMethod`, fora das duas portas do delta
  (`engines/puller.cpp:540–549`). O dreno de E não espera a thread que roda `PopAsyncFlushes` e os
  callbacks (`fence_manager.h:338–349`). Um report ainda pode escrever os bytes por `memcpy`
  (`query_cache.h:253–267`) enquanto B lê. O mesmo vale para um poll de B sem tíquete, ou com um tíquete
  anterior já concluído (`engines/puller.cpp:431–434`). Em `force`, o prefixo de A termina antes de B
  alcançar esses sítios. Relaxar a intercalação no convidado não autoriza uma corrida de memória no host.
  O escalonador também testa e despacha cada canal antes de testar o próximo (`native_semaphore.h:30–42`).
  Num roteiro com A já satisfeito pela entrega e B pronto, o delta permite B antes de A, mesmo dentro de
  uma chamada de `ResumePending`. A sonda com o helper real deu A→B com entrega prévia e B→A com entrega
  no despacho de B. A exigência de sequência igual à de `force` precisa distinguir esse caso da ordem
  que se pretende preservar. **Fecha quando** o desenho define onde a primeira fatia pode correr com o
  prefixo aberto, como ficam protegidas as leituras que podem alcançar bytes do relatório e em que ponto se
  cobra a espera de A. Cobrir acquire novo e poll de B sobre a mesma palavra, a reentrada
  `Scheduler::Push → ResumePending` (`control/scheduler.cpp:44–64`) e o caso em que B passa A.
  Testar separadamente a ordem preservada e a intercalação declarada.

- **[B] SP-T-B2 — Parar o split não completa a entrega.** Uma mudança de precisão em jogo pode chamar
  `Drain(); Stop(false)` (`gpu_split.cpp:83–95`). O join em `Stop` só aguarda E (`:175–195`).
  O gerente e a thread de fences seguem vivos. Se um report ainda estiver no prefixo, a regra
  “parada do split conta como entregue” permite ao canal voltar ao poll sem o `release` do marcador,
  com o mesmo risco de ler enquanto o callback escreve. Parar a sessão pode cancelar o consumidor,
  pois ele deixa de executar. **Fecha quando** a transição com o canal vivo honra o prefixo antigo ou
  demonstra que ele terminou antes de voltar ao poll. O callback precisa conservar um destino válido
  até publicar ou ser descartado. Distinguir a espera ociosa (comando, conclusão ou parada) da espera
  obrigatória do passo 3b (conclusão ou cancelamento). Uma fila não vazia satisfaz o primeiro predicado
  mesmo com o tíquete pendente, e não pode liberar nem fazer girar o segundo.
  Cobrir parada/reinício com o mesmo gerente e o callback retido, fila não vazia em 3b e
  `NotifyShutdown` durante a espera (`gpu_thread.cpp:179–203`).

- **[D] SP-T-D2 — Medir a fatia que chega ao Engine antes da entrega.** SP-T atua na fome de E do
  Gargalo 1 de `critical-path-study.md` §4. A emissão ainda pode chamar `CatchUpRender(ReleaseFences)`
  e `scheduler.Flush` (`vk_rasterizer.cpp:3879–3882`, `vk_fence_manager.cpp:23–45`), e o primeiro
  despacho pode drenar E ou encontrar um canal já suspenso. Contar trabalho consumido por E antes da
  entrega, além de trabalho que F publicou. Se os 130 ms/s brutos de `095412` reaparecerem no poll,
  em E ou na cauda do quadro, o gargalo continua. No A/B do trajeto fixo, `force` é o controle de brilho,
  folhagem e ordem, `quiet` é a referência de ganho. Manter `gpu_list_reads=verify` como controle de
  divergência nova e conferir também a meta de pelo menos 1,5 ms na Base, o `1% low` e os quadros acima
  de 40 ms.

**Rodou:** leitura dos caminhos de acquire, escalonador, split e fences, e sonda C++ com três predicados
de acquire e dois roteiros de ordem. **Não rodou:** Etapa 0 já relatada, harness e A/B do SP-T ainda sem implementação.

### 32.123 SP-T parado: decisão sobre o parecer 32.122 e a medida que decide a retomada (planejador, 2026-11-22; sobre `14da82e2`)

- **SP-T-B1 e SP-T-B2 procedem.** Com o prefixo do tíquete aberto, qualquer leitura de palavra pela Frente, de
  qualquer canal, pode correr com o callback que escreve os mesmos bytes; e parar o split não entrega o prefixo.
  A única forma segura é um portão global: toda leitura de palavra e todo poll, de qualquer canal, esperam o tíquete
  pendente, e os canais suspensos são conferidos antes do canal que chegou à leitura.
- **Com esse portão o ganho é só a fatia entre a espera e a próxima leitura de palavra da Frente.** Em `095412` há
  ~3.200 leituras com dreno por segundo (1.970 acquires novos e 1.215 polls): a próxima leitura vem, em média, em
  ~0,3 ms de pipeline, contra ~0,69 ms de espera. A fatia provável fica abaixo do critério de 1,5 ms por quadro
  (hipótese, pela conta; não medido).
- **Decisão: SP-T `parado`.** Três pareceres seguidos cortaram o passo, e desenhar a quarta versão sem medir a fatia
  repetiria o erro que a 32.116 apontou nos planos anteriores. SP-T-B3 fica como está (opt-in em `plan.md` 4).
- **O que o retoma: SP-T-M, medida sem mudar comportamento** (classe localizada; ao codador depois do VM-0-D3). No
  relatório, nível `medium`: por espera forçada, o tempo até a próxima leitura de palavra da Frente (acquire com
  dreno ou poll, de qualquer canal) e o trabalho que o E consumiria nesse intervalo, em ms por quadro, com média e
  p95. Fatia de 1,5 ms por quadro ou mais na Base: o desenho volta com o portão global. Abaixo disso: SP-T `retirado`.
- **SP-T-D2:** incorporada à SP-T-M (conta o que o E consome, não o que a Frente publica).
- **Ordem a partir daqui:** camada 2 do SP (teto medido de 10,6 ms), com desenho próprio; VM-0; SP-T-M quando o
  codador estiver livre.

### 32.124 SP-T retomado: delta do portão global, resposta ao parecer 32.122 (planejador, 2026-11-22; sobre `319af4f7`)

O usuário retomou o item (2026-11-22: rodadas de revisão não são custo se houver ganho sem colateral). O desenho
segue; a **implementação** só começa se a SP-T-M de 32.123 mostrar fatia de 1,5 ms por quadro ou mais na Base.

**SP-T-B1, onde a fatia corre com o prefixo aberto e onde se cobra a espera.**

1. **Um tíquete aberto por vez, global.** "Prefixo aberto" é um tíquete emitido e ainda não entregue.
2. **Com o prefixo aberto a Frente só faz o que não lê palavra de semáforo nem bytes de report:** ler listas, rodar
   macros, enviar entradas e responder acquire por prova (nota na fila ou `gequal` publicado, que não leem memória).
3. **Portão único antes de toda leitura.** Os sítios que leem a palavra ou decidem por ela chamam antes o mesmo
   `SettleDelivery`: o acquire novo que precisa do dreno em `ProcessSemaphoreTriggerMethod`, `CanResumeNativeAcquire`
   (qualquer canal, com ou sem tíquete próprio), `ResumeNativeAcquire` e a própria emissão de um tíquete novo. Com
   prefixo aberto, `SettleDelivery` faz a espera obrigatória da entrega; sem prefixo, nada. Nenhuma leitura da Frente
   corre com os callbacks do prefixo.
4. **Onde A é decidido.** No primeiro ponto de poll do escalonador depois da entrega (o `ResumePending` do fim do
   `Scheduler::Push` em curso, ou a volta ociosa). `SettleDelivery` chamado de dentro do despacho de B não reentra no
   escalonador.
- **Ordem preservada (testada à parte):** se A depende de um release que B envia, a sequência é a do `force`.
- **Intercalação declarada (testada à parte):** se a entrega, a CPU ou outro canal já satisfizeram A, o despacho de
  B em curso termina antes de A ser conferido; no `force` A viria antes. Em `095412` o caso de partida é 0 de 189/s.
  Alcance: A e o canal despachado nesse intervalo. Contador: decisões de A depois de um despacho alheio com a palavra
  já atendida na primeira leitura.
- **Testes:** acquire novo de B e poll de B sobre a mesma palavra de A com o prefixo aberto (a leitura só acontece
  depois da entrega); reentrada `Scheduler::Push` → `ResumePending`; os dois roteiros do parecer (A→B e B→A), cada um
  no seu grupo; mutação que tira o portão de um dos sítios.

**SP-T-B2, parada e as duas esperas.**

- **Parar ou reiniciar o split com a sessão viva** (por exemplo `Drain(); Stop(false)` na mudança de precisão) passa
  antes por `SettleDelivery`: o gerente e a thread de fences continuam vivos, então a entrega chega. Não existe mais
  "parada do split conta como entregue".
- **Fim de sessão:** o estado do tíquete é compartilhado entre a Frente e o marcador, que o mantém vivo até publicar
  ou ser descartado; o desmonte marca o tíquete como cancelado e acorda quem espera.
- **Duas esperas, dois predicados.** Ociosa: acorda por comando, entrega ou parada, com teto de 1 ms. Obrigatória
  (`SettleDelivery`): acorda só por entrega ou cancelamento, na condição do próprio tíquete; fila não vazia não a
  libera nem a faz girar. `NotifyShutdown` cancela o tíquete, a espera obrigatória retorna e o laço sai.
- **Testes:** parada e reinício do split com o mesmo gerente e o callback retido; fila não vazia durante a espera
  obrigatória; `NotifyShutdown` durante ela; marcador que roda depois do desmonte do estado.

**SP-T-D2:** incorporada. Os contadores medem o trabalho que o E consumiu antes da entrega, além do que a Frente
publicou, e onde a espera reaparece (no portão, no E ou na cauda). No A/B do trajeto fixo: `force` é o controle de
brilho, folhagem e ordem; `quiet` é a referência de ganho; `gpu_list_reads=verify` controla divergência nova;
critérios: pelo menos 1,5 ms na Base, `1% low` e quadros acima de 40 ms.

### 32.125 Parecer do delta SP-T (32.124) sobre `effc1f00` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: SP-T-B1. SP-T-B2 fechado no desenho: a transição com sessão viva
espera a entrega real, e o desmonte cancela a espera com o destino do callback ainda válido. A revisão do diff
confere a saída de dentro de `DispatchCalls` e `ResumePending` após cancelamento, antes de qualquer leitura.

- **[B] SP-T-B1 — Macros e listas podem ler os mesmos bytes do prefixo.**
  O delta permite rodar macros e ler listas enquanto o prefixo está aberto. Uma macro na Frente pode tomar
  o ramo `ReadUnsafe` de `MacroReadMd::AnswerRead`, que chama `ReadBlockUnsafe`, ou o ramo com dreno de E e
  leitura por `ReadMacroMemory` (`maxwell_3d.cpp:367–375,1313–1340,1403–1415`). Uma lista retomada com
  `command_resume_offset != 0` perde a elegibilidade da cópia de submissão e pode cair em `UnsafeRead`
  (`dma_pusher.cpp:228–244,331–346`). As duas rotas aceitam endereços do convidado. O marcador espera a
  cópia do callback, mas esses leitores passam fora de `SettleDelivery`. Um report pendente pode escrever
  a mesma faixa por `memcpy` (`query_cache.h:253–267`, `memory_manager.cpp:482–522`). O dreno que espera E e R
  não espera esse callback (`gpu_split.cpp:337–356`, `fence_manager.h:338–349`).
  **Fecha quando** o desenho especifica quais operações podem passar com dados já copiados ou prova de
  disjunção, e onde os acessos vivos sem prova encontram o portão antes de tocar os bytes. Cobrir macro e
  lista retomada sobre a faixa de um callback retido, além dos casos de acquire da 32.124. Dizer se o
  portão é obrigatório também para o acquire novo satisfeito por nota e para o retorno por nota de um canal
  já suspenso. Isso fixa a janela que a SP-T-M deve medir.

- **[D] SP-T-D3 — O próximo portão pode ser o poll da mesma submissão.** Na rota comum
  `Scheduler::Push` → `DispatchCalls`, o acquire encerra o processamento da lista, o fim de lista
  é enfileirado e publicado, e `Push` chama `ResumePending` antes de a Frente retirar outro comando
  (`dma_pusher.cpp:95–110,362–366`, `control/scheduler.cpp:44–64`, `gpu_thread.cpp:49–60,86–105`).
  Num roteiro com apenas A suspenso, se esse poll passa pelo portão, ele é o limite da fatia. Medir
  até o primeiro portão efetivo, inclusive o poll da mesma submissão e os acessos vivos do B1.
  Distinguir por sítio e pelo trabalho que E consumiu antes desse ponto. A fatia observada após o retorno
  do `force` serve à triagem, limitada pela latência de cada entrega e pelo custo de emitir o marcador.
  Uma medição até o próximo acquire com leitura que pule polls obrigatórios pode inflar a estimativa
  frente aos 1,5 ms por quadro. O SP-T continua mirando a fome de E do Gargalo 1 de
  `critical-path-study.md` §4. A medida decide se cabe implementação. O A/B com `quiet` decide se cai
  o tempo de quadro e a cauda, e `force` continua como controle de imagem e ordem nos roteiros definidos.

**Rodou:** leitura dos caminhos de acquire, macro, lista, agendamento, fence e parada, e conferência da hipótese
contra o Gargalo 1. **Não rodou:** SP-T-M, harness ou A/B, que dependem da instrumentação ou da implementação.

### 32.126 Relato: SP-T-M entregue, a linha `Forced fence wait slice` (codador, 2026-11-22; verificado no código e no harness, não medido em jogo)

- **O que mede (grupo `split`, nível `medium`).** Por espera forçada (`ForceFencesForAcquire`): o tempo da espera, o intervalo até a
  próxima leitura de palavra da Frente (`ReadNativeSemaphoreWord` e a leitura direta do acquire: acquire com dreno ou poll,
  de qualquer canal), a fatia (o menor dos dois) e o trabalho que o E consumiu no intervalo (ticks das entradas que o E
  terminou; a entrada em curso no fim do intervalo fica de fora). Por espera: média e p95 do intervalo (p95 é a borda
  superior do balde de potência de dois em us). Por segundo: ms/s de cada um; **por quadro = ms/s ÷ FPS** (o relatório não
  tem contagem de quadros).
- **Lacunas decididas.** (1) A fatia é a observada após o retorno do `force` (triagem, como 32.125 SP-T-D3 pede para ler). Não
  separa por sítio e não conta acessos vivos de macro e lista (SP-T-B1 de 32.125): o pedido era só a janela de 32.123/32.124.
  (2) Uma espera cortada por outra antes de qualquer leitura é contada à parte. (3) Na primeira janela da sessão a
  conversão do intervalo em us usa um relógio ainda não calibrado (balde 0).
- **Interferência (`measurement.md` 2).** Com o grupo e o nível ligados: dois relógios por espera forçada, um por leitura
  de palavra (só testa um atômico), uma escrita sem leitura-modificação por entrada de anel que o E termina. Desligado: um
  carregamento relaxado por leitura de palavra e por entrada de anel; sem relógio nem trava.

### 32.127 Delta do SP-T: os acessos vivos da Frente passam pelo portão, resposta ao parecer 32.125 (planejador, 2026-11-22; sobre `853a1ca2`)

SP-T-B1 procede: macro e lista também leem memória viva do jogo. A regra de 32.124, item 2, fica assim.

- **Com o prefixo aberto a Frente só usa dado já copiado ou não lê memória do jogo:** palavras de lista que vêm da
  cópia da submissão; leitura de macro respondida pela foto (o acerto do MD); escrita e envio de entradas; acquire
  novo atendido por nota e retorno por nota de canal suspenso (nenhum dos dois lê a palavra, por isso passam sem
  portão).
- **Todo acesso vivo chama `SettleDelivery` antes de tocar os bytes.** Além dos sítios de acquire de 32.124: os dois
  ramos de `MacroReadMd::AnswerRead` que leem memória (`ReadUnsafe` e o dreno com `ReadMacroMemory`); a leitura de
  lista sem cópia de submissão (`UnsafeRead` em `DmaPusher::Step`, inclusive a entrada retomada com
  `command_resume_offset != 0`); e a leitura das listas escritas pela GPU (snapshot e leitura por entrada). O portão é
  um ponto só no código, chamado por esses sítios; um sítio novo de leitura viva na Frente sem ele é erro de revisão.
- **Poll sem leitura não é portão (SP-T-D3).** O poll do canal suspenso sem nenhum despacho desde a emissão (o
  `ResumePending` do fim do mesmo `Scheduler::Push`) devolve "não pronto" sem ler e sem esperar. Poll depois de um
  despacho passa pelo portão e então lê.
- **Testes a mais:** macro com leitura viva e lista retomada sobre a faixa de um callback retido (a leitura só ocorre
  depois da entrega); macro atendida pela foto e acquire por nota passam com o prefixo aberto; mutação que tira o
  portão de cada sítio novo.
- **A SP-T-M entregue (32.126) é teto, não a fatia.** Ela mede até a próxima leitura de palavra e não vê os
  portões de macro e de lista deste delta, então superestima. Leitura: teto abaixo de 1,5 ms por quadro na Base,
  SP-T `retirado`; teto acima, a medida ganha os sítios novos antes de qualquer implementação.

### 32.128 Parecer do delta SP-T (32.127) sobre `40f89b3a` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: SP-T-B1 (reincidente). SP-T-B2 e B3 fechados no desenho.

- **[B] SP-T-B1 — Classificar pelo acesso real aos bytes, inclusive no Engine.** O delta põe os ramos
  `ReadUnsafe` e `ReadMacroMemory` atrás do portão e ao mesmo tempo isenta o acerto do MD como dado copiado.
  `macro_read_md.h:618–648` mostra que a foto registra a validade, e um `Hit` em `snapshot` chama
  `ReadUnsafe`. Só o ramo de encaminhamento em `snapshot` devolve `read_forward` diretamente.
  `verify` faz a leitura comparativa e a drenada (`:651–659`). A sonda com `AnswerRead` real obteve 5 no
  miss, depois 7 no hit após alterar o modelo de memória, com uma chamada a `ReadUnsafe` e sem segundo dreno.
  A cópia da submissão também prova apenas de onde vêm as palavras da lista. Decodificá-las pode publicar
  um método DMA que escreve memória viva em E (`dma_pusher.cpp:809–842`, `gpu_split.cpp:561–570`).
  O preenchimento por constante de 1 ou 2 bytes de `MaxwellDMA::Launch` chama `WriteBlockUnsafe` sobre o
  endereço do convidado (`maxwell_dma.cpp:96–115`). Se esse destino sobrepõe o report retido, pode escrever
  enquanto o callback copia o report (`memory_manager.cpp`, `WriteBlockImpl`; `query_cache.h:253–267`).
  `force` fecha esse prefixo antes de publicar o método seguinte. **Fecha quando** o desenho cobre o
  `Hit` real e define quais operações podem ser publicadas antes da entrega, considerando o que E fará
  ao consumi-las. Um teste precisa segurar o callback e mostrar o que ocorre com o hit de macro e com um
  DMA disparado por uma lista já copiada sobre a mesma faixa. Tirar cada guarda deve derrubar o caso.

  **Como eu faria, para o planejador.** Começaria conservador. Usaria o mesmo `SettleDelivery` antes de
  `ReadEnv::ReadUnsafe`, do primeiro `FlushPages` ou `ReadSafe` de um ramo vivo e antes de construir o
  leitor de lista viva ou pedir a composição que toca memória. Com o tíquete aberto, a Frente pode
  decodificar cópias próprias e preparar trabalho. Antes de publicar uma operação de E que possa tocar
  memória do convidado ou cujo efeito seja desconhecido, esperaria o marcador na Frente, fora das travas
  de cache, da fila e do escalonador. Liberaria publicação antecipada só para operações com efeito provado
  independente do prefixo. A suspensão fica pendente enquanto o marcador está aberto, inclusive quando
  há nota. No poll sem despacho, a conclusão já publicada tem precedência: poll com entrega confirmada
  decide, poll com tíquete ainda aberto devolve pendente. Propagaria cancelamento sem tocar os bytes.
  Usaria um teste com callback retido que registra `marker → leitura/escrita` na faixa comum e verifica
  progresso para uma operação independente. Uma nota de acquire novo pode continuar sendo calculada
  na Frente, sujeita à mesma guarda antes de publicar os efeitos.

- **[D] SP-T-D3 — A medida atual pode errar para os dois lados.** A SP-T-M de 32.126 ignora acessos de
  macro, lista e publicação que podem encurtar a fatia. No sentido oposto, `Scheduler::Push` faz
  `ResumePending` antes de outra submissão (`control/scheduler.cpp:44–64`). No `force` esse poll pode ler e
  fechar a amostra de 32.126. O delta pula esse poll enquanto a entrega estiver pendente e pode alcançar
  um despacho seguinte. Assim, o valor atual pode servir à triagem, mas ficar abaixo de 1,5 ms/quadro
  por si só não demonstra que o desenho fica abaixo do limiar. Mediria por causa do primeiro corte,
  incluindo o poll que seria pulado e os novos pontos protegidos, e quanto trabalho E poderia
  realmente consumir antes da entrega. O SP-T só ajuda o Gargalo 1 de `critical-path-study.md` §4 se
  esse trabalho reduzir a fome de E sem devolver a espera no próximo acesso. No A/B, conferir tempo de
  quadro e cauda contra `quiet`, e imagem e ordem contra `force`.

**Rodou:** leitura do desenho, dos caminhos reais de macro, DMA, agendamento e fence, e sonda C++ de miss seguido
de hit com `AnswerRead` real. **Não rodou:** baterias já relatadas, SP-T-M no Windows ou A/B do tíquete ainda sem implementação.

### 32.129 Delta do SP-T: guarda de leitura e de publicação, resposta ao parecer 32.128 (planejador, 2026-11-22; sobre `698be684`)

SP-T-B1 procede nas duas partes: o acerto do MD em `snapshot` lê por `ReadUnsafe`, e uma lista copiada pode publicar
um método que escreve memória viva no E. Adoto a forma proposta no parecer; substitui a regra de 32.127.

- **Guarda de leitura.** `SettleDelivery` antes de `ReadEnv::ReadUnsafe` (o que inclui o acerto do MD), antes do
  primeiro `FlushPages` ou `ReadSafe` de um ramo vivo, antes de construir o leitor de lista viva ou de pedir a
  composição que toca memória, e nos sítios de acquire de 32.124.
- **Guarda de publicação.** Com o tíquete aberto a Frente pode decodificar cópias próprias e preparar trabalho. Antes
  de **publicar** ao E uma operação que possa tocar memória do jogo, ou de efeito desconhecido, ela espera o marcador,
  fora das travas de cache, da fila e do escalonador. Publicação antecipada só para operação com efeito provado
  independente do prefixo; a primeira versão libera apenas escrita de registrador que não executa nada (a
  classificação de entradas que o MD já mantém, 14.2 e 14.3). Draw, dispatch, DMA, upload e chamada adiada esperam.
- **Acquire e poll.** A suspensão fica pendente enquanto o marcador está aberto, inclusive quando há nota; a nota
  pode ser calculada, e os efeitos dela esperam a mesma guarda. No poll sem despacho: entrega confirmada decide,
  tíquete aberto devolve pendente.
- **Cancelamento** propaga sem tocar os bytes.
- **Testes.** Callback retido que registra a ordem "marcador, depois leitura ou escrita" na faixa comum, para o
  acerto de macro e para um DMA disparado por lista já copiada; progresso de uma operação independente com o
  marcador aberto; tirar cada guarda derruba o seu caso.
- **O que isso faz ao ganho (hipótese).** Com a guarda de publicação o E só recebe escrita de registrador antes da
  entrega; draw e dispatch esperam. A fatia que sobra é o trabalho de decodificar e preparar na Frente, que não
  alimenta o E. O ganho provável fica perto de zero.
- **SP-T-D3 e a medida.** A SP-T-M de 32.126 erra para os dois lados e fica só como triagem. Decisão: a próxima
  partida lê essa linha; triagem abaixo de 1,0 ms por quadro na Base, SP-T `retirado`. De 1,0 ms para cima, a medida
  ganha o corte por causa (poll pulado, guardas de leitura e de publicação) e o trabalho que o E pode de fato
  consumir antes da entrega, antes de qualquer implementação.
