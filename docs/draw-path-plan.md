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
| SP | pipeline sem parada global e Trás mais leve | **`native_read_back=trap-async` com `idle`: 35,6 ms com o brilho certo** (teto 32,3 com o errado; 32.187). O que sobra é a GPU terminar o quadro antes da cópia (~4 ms por leitura). **Próximo: baixas adiantadas** como a referência; depois apagar `deliver`, `report_fences`, `list_draw_on_back`, BAL e `trap-own` | 32.182 a 32.187; `critical-path-study.md` 8 |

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

### 32.182 Leitura de volta por armadilha nos títulos nativos (`native_read_back`): o passo 0 e o relato (codador, 2026-11-25; sobre `ba8fa2e7`)

**Passo 0: por que o jogo lê exposição velha com `idle` e `use_reactive_flushing` ligado.**

- **Verificado:** no Vulkan, a leitura do jogo de uma página de buffer em cache nunca baixa o buffer.
  `RasterizerVulkan::GetFlushArea` só anota a leitura (`BufferCache::NoteCpuRead`) e pergunta ao cache de texturas; para
  buffer devolve `preemtive = true`, e `GPU::Impl::OnCPURead` volta sem operação de sincronia. `BufferCache::GetFlushArea`
  só o OpenGL chama. A proteção geral do reactive flushing pega a leitura e não traz nada de buffer.
- **Verificado:** nos canais nativos (`UsesNativeTiling`, `AsyncBufferDownloads()` falso) o dado de buffer escrito pela GPU
  só chega à memória do jogo pelo fence: `QueueDownload` (na escrita da GPU) enfileira só o que cai em `cpu_read_ranges`,
  `CommitAsyncFlushesHigh` copia no próximo `SignalFence` e `PopAsyncBuffers` escreve quando a thread de fences vê o fence
  do host (`FenceManager::ReleaseThreadFunc`) ou numa espera forçada. A primeira leitura de uma página só a anota: o que a
  GPU escreveu antes dela não vai.
- **Verificado:** o núcleo guarda a área devolvida por núcleo (`rasterizer_read_areas`, `HandleRasterizerDownload`); as
  leituras seguintes na mesma página não perguntam de novo. Hoje é inócuo (nada a trazer); qualquer baixa na leitura
  precisa derrubar essa área quando a GPU volta a escrever a página.
- **Verificado no `env-switches.md`; o momento da leitura do jogo é hipótese:** com `release_landing=at-once` (`sl134`) o
  release pousa quando a trás o roda, sem esperar a GPU do host, e com `idle` o acquire não espera fence. O jogo lê o buffer
  antes de a thread de fences entregar a cópia (ou antes de a trás gravar o compute que o escreve). Com `force` a espera do
  acquire fazia o pop entregar antes (V1.5: 6,8 a 21 MB/s de buffer na espera).
- **Hipótese, improvável:** página sem proteção por não estar em cache. Ela sai do cache numa escrita da CPU que o cache não
  segura (`WriteMemory`, `MarkRegionAsCpuModified`), mas volta quando a GPU sincroniza o buffer antes de escrevê-lo.
- **Conclusão:** com `idle` o brilho quebra porque, para buffer, só o fence entrega; o reactive flushing pega a leitura e não
  faz nada com ela. Mecanismo verificado no código; que a exposição seja um buffer lido assim é hipótese (os MB/s do V1.5
  apoiam). Derrubaria: o brilho quebrar com a leitura baixando o buffer (32.182 abaixo) e `idle`.

**Relato (codador, 2026-11-25; `ba8fa2e7..HEAD` do ramo do codador; experimento desligado por padrão).**

```text
Item: 32.182, passo 0 e os passos (1) e (3) do porte; (2) não feito. Commits: `ba8fa2e7..HEAD` (4 commits). Relato: esta seção.
Harnesses: policy-harness: 135 casos / 3.416 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, mais os
  processos isolados; back-stats-harness: 47 casos / 1.280 asserções, -O2 e ASan+UBSan, três ordens.
Mutações: 17 de 17 derrubadas por asserção (`policy-harness/mutants.sh`: 3 `nrb-*` do registro, 7 `rtb-*`, 7 `rtc-*`; controles do executor 10 de 10). Três rodadas: 5 mutantes não compilavam sob `-Werror` e foram reescritos.
msvc-check: 19 arquivos, 18 conferidos, 0 achados; `device_memory_manager.inc` só pelo includer. Um erro plantado em
  `DownloadMemoryForRead` foi pego pela instância em `vk_rasterizer.cpp`: os templates novos são vistos.
Não compilou na nuvem: `core/memory.cpp`, `video_core/gpu.cpp`, `vk_rasterizer.cpp`, `buffer_cache.h` (só o msvc-check).
Só o Windows confirma: o brilho com `idle nrt`, o quadro, e quantas leituras baixam por segundo e quanto esperam.
Custo esperado: desligado, um teste de `bool` por leitura de página em cache (`Read<T>`, `HandleRasterizerDownload`), no
  `RasterizerMarkRegionCached`, no `QueueDownload` e no `GetFlushArea`; nada por draw. Ligado: ver os riscos.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega; (2) pede dono, thread e lifetime novos do download (abaixo).
```

- **O que a referência faz e o que mudou aqui.** Lá as armadilhas substituem a proteção geral (reactive flushing
  desligado) e o gate é o título (`g_nx2_ampere`). Aqui o gate é o canal nativo que o cache de buffers já distingue
  (`AsyncBufferDownloads`), atrás da política; com `use_reactive_flushing` ligado (nossas partidas) a proteção geral é
  usada como está e a arma só derruba as áreas de leitura dos núcleos (contador de geração); sem ele, o núcleo protege só
  as páginas armadas (`ReadTraps::SelectiveProtection`). O `forced_flushed` de `image_info.cpp` não muda.
- **Melhorias sobre a referência:** o desarme vem antes do teste da área (página armada dentro de área guardada não paga
  o caminho lento a cada leitura); arma sem a política ou fora do espaço de endereços vira erro ou aviso contado; a
  lógica (rastreador, resposta da leitura, quando proteger) está em dois headers puros testados.
- **Fora do porte:** `EDEN_NX2_READ_CHECK`, downloads adiantados (`RecordEarlyDownloads`), `DownloadLanding`, reports
  pendentes (`NoteReportPending`) e palavras de lista devidas (`Nx2Slots`): dependem da leitura assíncrona ou de
  estruturas que não temos.
- **(2), leitura assíncrona, não feito; o que falta:** a baixa por leitura segue síncrona (`ReadDownload` com `Finish`,
  na thread que serve a operação de sincronia, com a trava do cache). Para a thread do jogo esperar só o seu download:
  `DownloadMemoryForRead` gravar e submeter sem `Finish` e guardar o tick; um `FinishReadDownloads` na thread do jogo
  esperar o tick e escrever a memória; com `render_thread=on` o tick só existe depois de a render reproduzir a gravação;
  e as escritas da CPU que chegam entre a submissão e o pouso (o `DownloadLanding` da referência). Pede desenho.
- **(3) feito:** com `trap`, a escrita da GPU de canal nativo não entra no `uncommitted_gpu_modified_ranges`; nada desses
  intervalos é copiado nos fences. Efeito esperado de passagem: o `quiet` (padrão) acha o acquire quieto mais vezes.
- **Lacunas decididas:** o lote das páginas lidas antes chama `DownloadMemory` por intervalo (um `Finish` por buffer com
  dado; a referência junta numa cópia); `cpu_read_ranges` só cresce (como hoje); área de textura grande esquece as
  armadilhas inteiras (uma arma a mais depois, nunca uma a menos); com proteção seletiva, leitura pelo caminho lento de
  página em cache não armada é servida da memória (como a leitura por fastmem dela).
- **Travas e threads:** a arma roda na trás, sob a trava do cache de buffers (`MarkWrittenBuffer`, `DMACopy`), e chama o
  núcleo (`read_trap_mutex`, folha). A leitura do jogo desarma (folha), solta, e toma a trava de texturas e depois a de
  buffers, uma de cada vez (`GetFlushArea`). A baixa corre na operação de sincronia, com as escritas seguradas aplicadas
  antes (`InvalidateGPUCache`), como já era.
- **Contadores:** linha `Read back (native_read_back=trap)` (`storage`, `medium`, só com a política): armas e MiB/s, armas
  do núcleo e áreas derrubadas, páginas protegidas e desarmadas, leituras que baixaram e a espera média e total na
  thread do jogo, downloads por leitura (próprios e das páginas lidas antes) e nos fences, com MiB/s.
- **Riscos:** imagem: leitura que corre com a arma lê o dado velho uma vez, como hoje. Travamento: nenhuma trava nova
  abaixo das existentes. Custo: cada leitura armada espera a trás servir a operação e o host terminar; muitas por
  quadro podem custar mais que a espera do acquire.
- **Rodada do Windows (uma `medio` por braço):** `pin combo ind sl134 qmdi idle nrt` contra `pin combo ind sl134 qmdi
  idle` (teto) e o controle de 32.181. Decidem: o quadro; na linha `Read back`, leituras que baixaram por segundo e a
  espera total em ms/s, e downloads nos fences perto de zero. O brilho só se vê na tela: captura só se piscar.

### 32.183 `native_read_back=trap` com `idle`: o brilho fica certo, o quadro piora para 47,6 ms pela baixa síncrona (planejador, 2026-11-25; `362b3b03`, `Release` nos quatro `.info`; `docs/logs/2026-11-25-nrt-362b3b0/`; uma `medio` por braço; **cena nova, embaixo da sacada**, `measurement.md`)

| Braço | Quadro | Trás na CPU | Imagem |
| --- | --- | --- | --- |
| `medio combo-sl qmdi` (controle) | 40,0 ms | 76% | certa |
| `medio pin combo ind sl134 qmdi idle` (teto) | 31,3 ms | 88% | lavada (névoa clara) |
| `medio ... idle nrt` | 47,6 ms | 63% | **certa** |
| `medio ... nrt`, sem `idle` (`083813`) | 50,0 ms | 60% | certa |

- **A hipótese de 32.182 se confirma:** com as armadilhas a cena volta ao contraste do controle (capturas
  `anexo-brilho-idle-*.webp`). A exposição vem de um buffer escrito pela GPU que a leitura do jogo não baixava.
- **O custo é a baixa síncrona:** linha `Read back`: 141 leituras/s que baixaram, **8,0 ms de espera cada**, 1.131 ms/s
  somados nas threads do jogo; 1.147 armas/s; 25,9 MiB/s baixados junto (páginas lidas antes); 0 nos fences
  (`PopAsyncBuffers` 0). A trás fica 96% ocupada; o jogo, parado esperando.
- **Sem `idle`, o `quiet` padrão passa a pular a espera** (previsto em 32.182): forçadas 38/s (eram 117/s) e 116/s puladas;
  o quadro segue preso pela baixa síncrona (137 leituras/s, 8,6 ms cada).
- **Não se sabe de que são feitos os 8 ms:** a operação de sincronia esperar a vez na fila da trás (96% ocupada), ou a
  GPU terminar o trabalho à frente. Isso decide o próximo passo: a leitura assíncrona da referência (32.182, item 2)
  tira só a segunda parte; a primeira pede que a baixa não passe pela fila da trás.
- **Próximo:** a leitura assíncrona, com um contador que separe as duas esperas.

### 32.184 Revisão de Carbon: os quatro furos de 32.182–32.183 e o plano completo dos quatro gargalos (Carbon, 2026-11-25; sobre `eac9a26` / `362b3b03`)

O texto integral sem cortes mora em `docs/plan.md` 2 (fonte da ordem); aqui fica o registro técnico permanente da área.

- **Retirada imediata do "não se sabe de que são feitos os 8 ms" de 32.183 (verificado no código + medido em `083231` vs `083517`):**
  1. **Furo 1 — 25× `Scheduler::Finish` por leitura em `BufferCache::DownloadMemoryForRead` (`src/video_core/buffer_cache/buffer_cache.h:357-379`):** em `083231`, `downloads for reads` foi só **`57/s` com `0,22 MiB/s` próprios**, mas o laço `for (const auto& [start, length] : ranges) before += DownloadMemory(start, length);` sobre `cpu_read_ranges` baixou **`25,66 MiB/s` extras** (116× mais bytes) com 1 `Finish` + 1 `vkQueueSubmit` por intervalo. `Back thread waits: Finish` saltou de `1,5–2,5/s` (`0,5 ms/s` em `083517`) para **`1.458,0/s = 333,5 ms/s`** (`~16,5 ms/quadro` na Trás) e `Vulkan worker submits` de `~1.195/s` para **`3.551/s`**. No `xLichx` (`buffer_cache.h:444-568`), `DownloadRangesMemory` faz 1 único staging/submit; além disso, `cpu_read_ranges` nunca encolhe, e sob read traps armados em toda escrita da GPU pré-baixá-lo é desperdício puro.
  2. **Furo 2 — Serialização dos 6 cores, inanição de `TickWork` e `CatchUpRender` incondicional:** (a) em `083231` (`Guest callbacks by core`), todos os 6 cores disparam traps (`23+30+29+24+23+15 = 144/s` `GPU-modified`) e enfileiram na fila única `sync_requests` (`ExclusiveServer`, `src/video_core/gpu.cpp:417-435`), somando os ~25 `Finish` dos cores anteriores quando batem juntos; (b) `gpu_thread.TickGPU()` (`gpu.cpp:428` → `gpu_thread.cpp:147-149`) fica retido atrás de `scheduler.Push` e dos `583 drains/s` + `878 cut waits/s` da Frente, enquanto na Trás só `TryPostDraw` (`vk_rasterizer.cpp:2136`) chama `gpu.TickWork()`, deixando `DispatchCompute` (`3.098/s`), `AccelerateInlineToMemory` (`210.190/s`) e `Clear` sem servir leituras até o próximo draw; (c) `FlushRegionForRead` (`vk_rasterizer.cpp:4000`) chama `CatchUpRender(MemoryFlush)` (`493/s = 18,2 ms/s`) mesmo quando não há textura nem query nem escrita gráfica postada na faixa.
  3. **Furo 3 — `use_reactive_flushing=true` desligou `SelectiveReadTraps` (`src/core/memory.cpp:493, 566-570, 602-619`):** em `083231`, `pages protected 0/s`; todas as páginas em cache perderam `MemoryPermission::Read` (`1.431.439 slow reads/s` no `CPUCore_0`) e `1.138 arms/s` derrubaram `rasterizer_read_areas` dos 6 cores **`949 vezes/s`**, subindo `Cache locks: other waiting` de `106,3 ms/s` para **`267,6 ms/s`** e `OnCPUWrite waiting` de `57,7 ms/s` para **`135,2 ms/s`**. Sob `native_read_back=trap`, páginas em cache não armadas devem manter `MemoryPermission::Read` mesmo com `use_reactive_flushing=true` (preservando `forced_flushed`), como no `xLichx` (`memory.cpp:490, 583-595`).
  4. **Furo 4 — Corrupção silenciosa CPU×GPU se o Read-back Assíncrono sair sem `DownloadLanding` / `PendingCpuWriteRanges`:** entre `RecordReadDownload` (Trás grava `CopyBuffer` sem `Finish`) e `FinishRead` (`scheduler.Wait(tick)` fora da Trás), outro core do jogo pode escrever na mesma página (escrita segurada em `GPUDirtyMemoryManager`, já na RAM). Sem filtrar `PendingCpuWriteRanges()` e chamar `ClearReplacedDownload` (`xLichx` `buffer_cache.h:517-546`, `vk_rasterizer.cpp:2973-2981`), `FinishRead` sobrescreve dados novos da CPU com bytes velhos da GPU. E sob `render_thread=on`, se um draw postado na `GPURender` escreveu storage/XFB no buffer da faixa, `RecordReadDownload` precisa alcançar `GPURender` antes de gravar `CopyBuffer`.
- **Roteiro fechado dos 4 gargalos (`plan.md` 2C, `40,0 → ~18,0 ms` embaixo da sacada):**
  1. **Gargalo 1 (`40,0 → 30,0–31,5 ms`, brilho exato):** read-back assíncrono (`RecordReadDownload` + `FinishRead` fora do `ExclusiveServer`) fechando os 4 furos acima + limpeza de `deliver`, `deliver-queries`, `report_fences` e `list_draw_on_back` sem mesh.
  2. **Gargalo 2 (`~30,5 → 27,0–28,5 ms`):** suporte a **Mesh Indirect (`vkCmdDrawMeshTasksIndirectEXT`)** em `SL-5` (`DrawCarried`, `vk_rasterizer.cpp:2939-2942`, cobrindo os `787/828 draws/s` = `95%` do Ocarina que derrubaram `ldo` em `071708` com `317,7 ms/s` de readback) + `SnapshotList` postado na `GPURender` sem `CatchUpRender` (`vk_rasterizer.cpp:3826`) + `BAL-1`.
  3. **Gargalo 3 (`~27,5 → 21,0–22,5 ms`):** passe único do draw na Trás (`32.171`: lookup + handles + delta mínimo de `Fill`) + upload inline (`44.033 catch-ups/s`) e queries/reports (`1.018 catch-ups/s`) postados na `GPURender`.
  4. **Gargalo 4 (`~21,5 → 17,5–19,0 ms`):** memo de UBO/SSBO em compute (`4,7` vs `1,9 ms`) e 3D (`354` misses vs `55` hits/draw), `P-4` corrigido, `TC-M2` na `GPURender`, e por último `SL-0` (PGO MSVC).


### 32.185 Parecer do planejador sobre 32.184: furo 1 confirmado, furo 3 atribuído errado (planejador, 2026-11-25; logs de `docs/logs/2026-11-25-nrt-362b3b0/`)

- **Furo 1 confirmado no log:** `Back thread waits: Finish` 1.498/s, 334 a 339 ms/s em `083231` e `083813` (com armadilhas),
  contra 1/s no controle `083517` e 30/s no teto `083055`. Já pedido ao codador da leitura assíncrona, antes dela: uma
  cópia e uma espera por leitura, e um modo que baixa só a faixa da leitura, se toda página do lote tiver armadilha própria.
- **Furo 3, retirada da atribuição:** as travas `other` ficam em 268 ms/s **também no teto sem armadilhas** (`083055`,
  267 ms/s), contra 106 no controle: o aumento vem do ritmo do `idle`, não das armadilhas. E as leituras lentas do núcleo
  0 são de **todos** os braços (controle 6,3 milhões/s, teto 3,1, armadilhas 1,4), quase todas leitura de contador: é o
  custo do `use_reactive_flushing` ligado, anterior a 32.182. Proteção seletiva com ele ligado pode valer, mas como item
  próprio, medido contra o controle; não explica os 8 ms.
- **Furos 2 e 4:** o 4 (escritas da CPU entre a submissão e o pouso, e a ordem com a render) já está no pedido do codador;
  o 2 (fila única do `ExclusiveServer`, `TickWork` em compute e upload inline, `CatchUpRender` incondicional na leitura) é
  hipótese plausível sem medida; o contador de fila contra GPU pedido ao codador a decide.

### 32.186 Leitura de volta mais barata: a espera repartida, uma baixa por leitura e os modos novos (codador, 2026-11-25; sobre `9708a2a4`)

- **Contador da espera (feito):** linha `Read back wait (native_read_back=...)` (`storage`, `medium`, com a política fora
  do padrão), por leitura que baixou: fila até a operação de sincronia começar na thread que a serve, a operação sem a
  GPU do host, a espera da GPU do host (o `Finish` das baixas de buffer da leitura) e o acordar da thread do jogo. Vale
  também para `trap`. Interferência: quatro carimbos por leitura, só com a linha; a espera do catch-up da render
  continua na linha `Render thread` (sítio `MemoryFlush`), dentro da "operação".
- **(a) Uma baixa por leitura (feito; muda `trap`, mesmos bytes):** com mapas de memória (Vulkan),
  `BufferCache::DownloadMemoryForRead` junta as cópias da faixa da leitura e das páginas lidas antes
  (`CollectReadCopies`, a mesma coleta e limpeza de `DownloadBufferMemory` por faixa e buffer, a da leitura primeiro) e
  as grava numa staging só, com um `Finish` (`LandReadCopies`), como a cópia única da referência. Antes: um `Finish`
  por buffer com dado em cada faixa (1.498 `Finish`/s na trás para 57 a 141 leituras/s, 32.183). Sem mapas (OpenGL),
  como antes. A linha `Read back wait` diz baixas por leitura/s, `Finish` e cópias de buffer (o `Finish` de antes) por
  baixa. Visto de passagem, não mudado: a coleta de `DownloadBufferMemory` anda a faixa inteira com a base de cada
  buffer; uma faixa que cruza dois buffers sairia com deslocamento errado no primeiro (herdado do yuzu; hipótese de que
  não ocorre, as faixas são páginas de buffers alinhados em 64 KiB).
- **Armadilhas esquecidas também fora do canal nativo (feito; muda `trap`):** a leitura com outro canal corrente devolvia
  a área ao núcleo sem esquecer as armadilhas dela; uma página ainda armada ali não armava de novo na próxima escrita da
  GPU de canal nativo (parte já armada, nenhuma arma no núcleo, área mantida) e a leitura seguinte dentro da área lia
  velho, salvo outra arma qualquer derrubar as áreas. Agora `RasterizerVulkan::GetFlushArea` chama
  `BufferCache::ForgetReadTraps` também nesse ramo: toda área que um núcleo guarda teve as armadilhas esquecidas ao
  nascer.
- **(b) `native_read_back=trap-own` (feito; experimento desligado, perfil `nrto`):** como `trap`, mas
  `BufferCache::ReadTrapFlushArea` não junta a leitura a `cpu_read_ranges`: a baixa é só da área da leitura. Conferido
  no código se toda página lida antes e escrita depois pela GPU tem a própria armadilha:
  - **Verificado:** toda escrita da GPU em buffer passa por `QueueDownload` (`MarkWrittenBuffer`, e o espelho do
    `DMACopy`), que no canal nativo arma (`ArmReadTraps`) as partes ainda não armadas; cada parte nova vai ao núcleo, que
    soma a geração e derruba as áreas de leitura de todos os núcleos (`Memory::Impl::RasterizerArmReadTraps`,
    `HandleRasterizerDownload`).
  - **Verificado:** com `use_reactive_flushing` ligado (a partida medida), a página em cache fica sem leitura
    (`RasterizerMarkRegionCached`); toda leitura dela vai ao caminho lento e confere a geração antes da área.
  - **Achado e fechado (commit anterior):** a leitura com canal não nativo corrente entregava a área sem esquecer as
    armadilhas; depois disso, toda área guardada teve as armadilhas esquecidas ao nascer, e a próxima escrita ali arma e
    derruba a área. Sem essa correção `trap-own` lia velho nesse caso; o lote de `trap` o cobria só se a página estivesse
    em `cpu_read_ranges`.
  - **Resta, contado:** arma fora do espaço de endereços (`outside the address space` na linha `Read back`) não protege
    nem derruba áreas; com `trap` o lote ainda pegava a página se lida antes. Com `trap-own`, esse contador precisa ficar
    em 0. A leitura que corre com a arma lê velho uma vez, como em `trap`.
  - **Lado da textura:** igual nos dois modos (o lote é só de buffer; a área de textura vem de
    `TextureCache::GetFlushArea` e não passa por armadilhas).
- **Passo 2, `native_read_back=trap-async` (feito; experimento desligado, perfil `nrta`; só Vulkan com mapas de
  memória, fora disso como `trap`).** Na leitura:
  - **Thread da trás (a operação de sincronia de `GPU::Impl::OnCPURead`):** aplica as escritas seguradas
    (`InvalidateGPUCache`), alcança a render (`CatchUpRender`), baixa texturas e queries como antes (síncrono) e, no
    cache de buffers, `CollectReadCopiesKept` (a mesma coleta, sem limpar o rastreamento: os bytes ficam modificados
    pela GPU até pousar, como as cópias de fence) e `RecordReadDownload`: cópias numa staging adiada,
    `BufferCacheRuntime::SubmitForHostRead` (`Scheduler::Flush`, sem `Finish`) e a entrada na fila
    (`ReadDownloads::Queue`, `buffer_cache/read_downloads.h`). Devolve o tick (`TakeReadDownloadTick`) e segue.
  - **Render thread:** nada novo; com `render_thread=on` o catch-up de `FlushRegionForRead` a deixa parada, a trás grava
    a cópia direto no scheduler e o `Flush` dá um tick real (a referência não tem render thread).
  - **Thread do jogo (`RasterizerVulkan::FinishRead`):** espera o tick no semáforo mestre sem trava
    (`WaitForHostRead`; não `Scheduler::Wait`, que pode dar `Flush` e mexer no teto da render), depois, sob
    `buffer_cache.mutex`, pousa todas as entradas até o tick, da mais velha à mais nova (`LandReadDownloads`): escreve a
    memória do jogo, tira os bytes de `gpu_modified_ranges` e entrega a staging ao anel de morte (liberada no próximo
    `TickFrame` da trás). Nenhuma trava nova; ordem: só a do cache de buffers, sem outra por baixo.
  - **Escritas entre a submissão e o pouso:** escrita da GPU (`QueueDownload`): o pouso mantém os bytes (o valor da hora
    da leitura, como o síncrono) e eles continuam modificados pela GPU, para a leitura seguinte baixar de novo. Memória
    do jogo com bytes mais novos (escrita da CPU aplicada por `WriteMemory`/`ClearDownload` ou
    `InlineMemoryImplementation`, baixa síncrona, descarte): esses bytes **não pousam** (pula a sobreposição).
  - **Resíduo declarado (relaxado, igual ao `fence` padrão):** escrita da CPU coletada e ainda não aplicada quando o
    pouso chega é sobrescrita pela cópia velha e depois reaplicada da memória já sobrescrita; é a mesma janela do pouso
    das cópias de fence (`PopAsyncBuffers`, que o `EDEN_LIST_DIAG` só observa). A referência fecha isso com
    `DownloadLanding` (a escrita do núcleo espera o pouso) e `PendingCpuWriteRanges`; não portado: toca o caminho de
    escrita dos núcleos e o gerenciador de sujos. Dados inline de motor da GPU sobre a área contam como substituídos
    (hipótese: raro).
  - **Diferenças da referência:** sem `in_flight` (uma segunda leitura da mesma página em voo baixa de novo e pousa
    depois, na ordem); sem downloads adiantados nem conferência (`EDEN_NX2_READ_CHECK`); o lote das páginas lidas antes
    entra na mesma entrada, sem repetir bytes (`ReadCopies::taken`). A espera da fila da trás continua: a operação ainda
    passa pela fila (ver abaixo).
  - **Fila da trás, leitura do código (hipótese até a rodada):** `TickWork` roda a cada draw, clear e dispatch, então a
    fila espera no máximo um item de trabalho da trás, salvo quando ela está parada numa espera (acquire, `Finish`,
    catch-up). Tirar a fila pede servir a leitura sem a operação de sincronia: a gravação da cópia mexe no scheduler e no
    rastreamento, que são da trás; com `render_thread=on`, também no catch-up da render. Não é pequeno nem seguro: não
    feito. A linha `Read back wait` diz quanto pesa (`queue`).
  - **Contadores:** linha `Read back wait`: leituras servidas em voo/s, MiB/s pousados pelo leitor e substituídos antes
    do pouso; no `host GPU` entra a espera e o pouso na thread do jogo.

```text
Item: 32.186 (passos 1, 2 e 3 de 32.182 item 2; (a) e (b) do planejador). Commits: `9708a2a4..HEAD` (6 commits). Estado:
  entregue, `trap-own` e `trap-async` desligados por padrão; (a) e o esquecimento fora do canal nativo mudam `trap`.
Harnesses: policy-harness: 142 casos / 3.465 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12, mais os
  processos isolados; back-stats-harness: 47 casos / 1.280 asserções, três builds e ordens.
Mutações: 14 de 14 derrubadas por asserção (7 `rdl-*`, 7 `nrb-*`, 4 delas novas); controles do executor 10 de 10.
msvc-check: 14 arquivos, 14 conferidos, 0 achados; um `static_assert` plantado em `RecordReadDownload` foi pego pela
  instância de `vk_rasterizer.cpp`.
Não compilou na nuvem: `buffer_cache.h` (templates), `gpu.cpp`, `vk_rasterizer.cpp`, `vk_buffer_cache.cpp`,
  `back_thread_stats.cpp` (só o msvc-check e o back-stats-harness).
Só o Windows confirma: o quadro e o brilho de cada braço; a repartição da espera; `Finish` por baixa perto de 1.
Custo esperado: desligado, um teste de `bool` em `QueueDownload`, `ClearDownload` e `InlineMemoryImplementation`.
Lacunas locais decididas: acima (resíduo das escritas da CPU coletadas, inline de motor, sem `in_flight`).
Parei por: fim da entrega.
```

- **Rodada do Windows (`cbbd8617`, `Release`, 2026-11-25; agente no PC do usuário, entrada pelo servidor de
  depuração; medido, uma `medio` por braço).** Embaixo da sacada, janela de 30 s depois de assentar
  (`perf_report --from/--to`); logs `20261125-095456` (teto), `-095746` (`nrt`), `-100241` (`nrto`) e `-100511`
  (`nrta`), todos `_Main_custom_cbbd861`. Médias dos 5 últimos relatórios da cena.

  | Braço | Quadro | `1% low` | >40 ms/min | Brilho | Espera por leitura: fila / op. / GPU do host / acordar (µs) | Baixas/s, `Finish` e cópias por baixa | `Finish`/s da trás |
  | --- | --- | --- | --- | --- | --- | --- | --- |
  | teto `idle` | 32,3 ms (31,0 FPS) | 24,0 | 16 | véu branco (o errado de 32.183) | n/a | n/a | 12 |
  | `nrt` | 41,6 ms (24,0) | 18,9 | 1.028 | certo | 3.193–3.539 / 40 / 1.470–1.588 / 8 | 144–161; 0,41 `Finish`; ~3,1 cópias | 67 |
  | `nrto` | 52,8 ms (18,9) | 16,0 | 1.137 | certo | 479–508 / 21 / 302–308 / 8 | 1.201–1.260; 1,00; 1,00 | 1.201 |
  | `nrta` | 35,6 ms (28,1) | 22,6 | 78 | certo | 1.197–1.502 / 40 / 3.861–4.280 / 7 | 126–132; 0,00; ~5,1; em voo 126–132/s, pousados ~39 MiB/s, substituídos ≤0,03 MiB/s | 0,5 |

  - Linha `Read back`: `outside the address space` 0/s em todos os relatórios dos três braços (30, 64 e 26
    relatórios); downloads nos fences 0/s; leituras que baixaram: `nrt` 144–161/s (~5 ms cada), `nrto` 1.201–1.260/s
    (~830 µs), `nrta` 126–132/s (~5,4 ms, agora na thread do jogo).
  - **Leitura (hipótese, para o planejador):** no `nrt` a espera é sobretudo fila da trás (~3,3 ms de ~5). O `nrto`
    baixa só a área lida e multiplica as leituras por ~8 (as páginas lidas antes deixam de vir no lote), e cada uma paga
    um `Finish`: pior quadro dos três. O `nrta` tira o `Finish` da trás (0,5/s) e chega a 35,6 ms, 3,3 ms acima do teto,
    com o brilho certo.
  - Ressalvas: `draws per frame` do `perf_report` difere (19, 23, 22, 19); o teto, sem o brilho certo, não é a mesma
    imagem. O servidor de depuração esteve ligado nas quatro (só `status` e `frame_times` durante a janela); o overlay
    de desempenho foi aberto 5 s depois da cena no `nrto` e no `nrta`. Uma partida por braço.
- **Visto de passagem, não mudado:** `RangeSet::operator=(RangeSet&&)` em `common/range_sets.inc` não tem `return
  *this` (comportamento indefinido se for instanciado); a fila de `read_downloads.h` evita a atribuição por movimento.

### 32.187 Leitura da rodada de 32.186: `trap-async` é o primeiro braço com o brilho certo abaixo do controle (planejador, 2026-11-25; números do registro do agente que rodou pelo servidor de depuração, em 32.186; uma `medio` por braço, sem controle na mesma sessão)

- **`nrta` 35,6 ms com o brilho certo:** 3,3 ms acima do teto `idle` (32,3, imagem errada) e ~4,4 ms abaixo do controle
  `combo-sl qmdi` de 32.183 (40,0, outra sessão: comparação de grau baixo). `Finish` da trás 0,5/s.
- **O que sobra no `nrta` é a GPU, não a fila:** por leitura, fila 1,2 a 1,5 ms e GPU do host 3,9 a 4,3 ms, 126 a 132
  leituras/s na thread do jogo. A cópia entra na fila da GPU atrás do trabalho do quadro e espera ele terminar.
- **`nrt` (41,6) é fila da trás** (3,2 a 3,5 de ~5 ms); **`nrto` (52,8) cai:** sem o lote, as leituras sobem ~8 vezes,
  cada uma com um `Finish`. `nrto` descartado; a condição dele (`outside the address space` 0/s) se cumpriu.
- **Próximo:** baixas adiantadas, como a referência (`xLichx` `1d471c6`, `BufferCache::RecordEarlyDownloads`): gravar a
  cópia das páginas armadas logo depois do trabalho que as escreve, para que a leitura do jogo ache o download pronto em
  vez de entrar atrás do quadro. Alvo, hipótese: o `nrta` chegar ao teto (~32 ms). Depois, apagar os descartados
  (`deliver`, `report_fences`, `list_draw_on_back`, BAL e o modo `trap-own`).
- **A próxima rodada inclui o controle `combo-sl qmdi`**, para o ganho ter par na mesma sessão.
