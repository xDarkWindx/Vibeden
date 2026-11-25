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
| SP | pipeline sem parada global e Trás mais leve | SL, BAL, P-4, QR-1 e o par sem o SL-2 medidos: a espera só mudou de lugar (32.156, 32.170, 32.173). **Ordem aprovada (32.174): tirar trabalho da trás em três passos (queries e fences; escritas; preparo do draw), a espera por último**; base `combo-sl` com `qmd_read=inline`. Passo 1 (`report_fences`, experimento desligado) `entregue` | 32.156 a 32.175; `critical-path-study.md` 8 |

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

### 32.156 Leitura da segunda rodada SL: a escada roda, o ganho médio não passa do ruído (planejador, 2026-11-23; `42c12d4f`)

Ocarina, sacada, Base `pin`, sem stats, overlay (média, `1% low`, quadros acima de 40 ms por minuto), uma partida por
degrau, capturas do usuário com a janela ainda assentando. Ruído do controle no mesmo dia: 36,2 e 37,7 ms.

| Degrau (cada um soma ao anterior) | Quadro | `1% low` | >40 ms/min |
| --- | ---: | ---: | ---: |
| controle | 37,7 ms | 22,8 | 177,7 |
| `front_wake=event,release_landing=fenced` | 35,3 ms | 25,0 | 3,7 |
| `acquire_equal=latched` | 36,0 ms | 25,7 | 0,0 |
| `front_release_notes=all` | 34,7 ms | 25,7 | 1,7 |
| `gpu_written_lists=indirect` | 36,0 ms | 24,4 | 21,6 |

- **Os travamentos acabaram** (32.155): os cinco degraus abrem, rodam 60 s e a imagem parada está certa nas capturas.
- **Média: previsto 32 a 33 ms no segundo degrau, medido 35,3 ms** (−2,4 ms contra o controle da rodada, −0,9 ms contra
  o da manhã). Abaixo do critério de 2,5 ms de `critical-path-study.md` 8.7 e dentro do ruído. A escada inteira fica
  entre 34,7 e 36,0 ms. **O ganho previsto pelo estudo não foi demonstrado.**
- **Cauda:** os degraus 2 a 4 ficam com `1% low` de 25 a 25,7 FPS e 0 a 3,7 quadros acima de 40 ms por minuto, que é a
  meta do `AGENTS.md` 1 para o trecho parado; mas o controle variou de 8,0 a 177,7 por minuto no mesmo dia, então também
  não está demonstrado.
- **Combo (mesma rodada, uma partida cada):** controle 37,4 ms (`1% low` 22,9; 116/min acima de 40 ms); com as cinco
  políticas 37,2 ms (22,3; 110/min). **Sem ganho nenhum.**
- **Conclusão:** o plano SL não rendeu quadro na Base nem no Combo. A conta do estudo (tempo morto medido) está de pé
  como medida, mas tirar a espera forçada não devolveu o tempo: a previsão de `critical-path-study.md` 8.6 caiu.
- **Falta para ler o porquê:** uma partida com stats em `event,fenced` (a espera forçada foi a zero? a fome do E caiu?) e
  o par do Combo. Sem isso não se sabe se a espera só mudou de lugar (o jogo esperando o pouso atrás do fence).

### 32.157 Por que a escada SL não rendeu: a espera mudou de lugar duas vezes e a Base é limitada pelo E (planejador, 2026-11-23; `42c12d4f`; `082940`, `084511`)

Base `pin`, stats `medium`, parado, uma partida por coluna; por quadro (mediana das 6 últimas janelas).

| | controle `095412` | `event,fenced` `082940` | mais `latched` e notas `084511` |
| --- | ---: | ---: | ---: |
| Quadro | 37,3 ms | 36,5 ms | 35,9 ms |
| E ocupado | 29,1 | 28,4 | 29,8 |
| E parado (dormindo + giro) | 8,2 (5,8 + 2,4) | 8,0 (4,8 + 3,3) | 6,1 (2,7 + 3,4) |
| F na espera forçada de fence | 5,0 | 0,3 | 0,3 |
| Drenos de acquire (quantos; F parada) | 107; 15,9 ms | 104; 15,7 ms | 28; 7,0 ms |
| Suspensões | 7,1 | 29,3 | 20,4 |
| Corte e leitura de lista (quantos; F parada) | 23; 1,5 ms | 38; 1,7 ms | 71; 10,5 ms |
| F no caminho de listas | 2,8 ms | 1,2 ms | 6,4 ms |

- **O SL-2 fez o que devia e a espera mudou de lugar:** a espera forçada foi a zero (767 puladas por segundo), mas cada
  release atrás do fence leva 562 µs para pousar (1.788 por segundo) e os canais passam a suspender quatro vezes mais.
- **SL-3 e SL-4 também fizeram o que deviam:** os drenos de acquire caem de 104 para 28 por quadro (413 acquires de
  igualdade por segundo respondidos sem dreno; 970 atendidos por release na fila; 7.088 sinais de QMD valorados por
  segundo, `mispredicted` 0 na janela). **E a espera mudou de lugar de novo:** com a F correndo solta, ela bate nas listas
  escritas pela GPU, 71 vezes por quadro e 10,5 ms parada, contra 23 e 1,5 ms.
- **A Base é limitada pelo E:** o quadro é E ocupado mais E parado. Com tudo ligado sobram 6,1 ms de E parado; mesmo
  zerando, o quadro com stats fica em ~30 ms. O ganho que restava nas esperas era de no máximo 8 ms, e 2 vieram.
- **O que os números apontam:** (1) as listas são a espera que sobrou na F (o tipo draw do SL-5 não foi feito e o modo
  `indirect` de hoje não mexe nisso); (2) depois, só o trabalho do E (23,3 ms na CPU mais ~4 ms bloqueado dentro do
  trabalho) separa a Base da referência sem render thread (23,0 ms num quadro de 24,4).
- **Sobre "sem thread, 20 contra 41":** os 20 FPS daqui são com o split inteiro desligado (`EDEN_GPU_SPLIT=0`, uma thread
  só); os 41 do Fritchii são com Frente e Trás separadas e só o render thread desligado. O par comparável é 28 contra 41.

### 32.158 SL-5, tipo draw, entregue por subagente e junto no `dev` (planejador, 2026-11-23; `9beddfdb` a `655fe485`; relato, não medido em jogo)

- **Levado sem leitura de volta em `gpu_written_lists=indirect`:** a chamada de macro 3D de duas palavras (0xe62) que só
  move as duas para a contagem e o primeiro vértice. A Frente põe marcadores (`Maxwell3D::FrontTakeListDraw`,
  `DmaPusher::CarryDrawEntry`); a trás copia as palavras para o slot, monta o comando de draw (contagem, 1, primeiro, 0)
  e desenha com `vkCmdDrawIndirect` (`RasterizerVulkan::DrawCarried`). Sem dreno de corte, espera da cópia nem `Finish`.
- **Cai no caminho antigo, contado por motivo:** instanciado ou instância base diferente de zero, quads, transform
  feedback, pipeline de mesh, leitura do parâmetro por outra macro, `macro_on_back`. Com `render_thread=on` o draw é
  emprestado, não postado. Um corte de render pass por draw levado.
- **Risco declarado pelo codador:** com marcadores, a checagem de pipeline assíncrono vê uma contagem enorme e pode pular
  um draw durante a compilação de shader (hipótese).
- **Conferido pelo planejador na junção:** `msvc-check` contra `60b347c1`, 17 arquivos, 0 achados; `frame-stats-harness`
  `o2` 508 casos; `back-stats-harness`. Relato: `gpu-written-lists-harness` 98 casos, 21 mutantes mortos;
  `command-list-harness`; `policy-harness`. Sem teste do caminho Vulkan nem partida.
- **Para medir, numa rodada só, quando o usuário quiser:** Base com as cinco políticas contra o controle; olhar grama e
  vegetação (foi onde o draw indireto antigo do Fritchii falhou).

### 32.159 Alvo do Combo: E em ~17 ms e R em ~16 ms; o que ainda está do lado do E (planejador, 2026-11-23; perfil `100521`, de antes da camada 2)

- **Alvo (usuário, 2026-11-23):** a divisão do Fritchii, E 16,7 e R 16,6 ms. A soma daqui já é a mesma (E ~22 + R ~11 =
  33 ms): trata-se de mudar de lado ~5 ms por quadro, não de acelerar o código.
- **Onde estão os ~22 ms do E no Combo (medido, por quadro; a camada 2 já mexeu em parte):** `TryPostDraw` 10,9 ms (a
  metade de buffers de `ConfigureSplitImpl` ~5,8; captura de handles ~1,5; `RenderViewState::Fill` e `Pack` ~1,8; o
  resto, pipeline e registradores); compute 4,0 ms (`DispatchCompute` 1,7 e upload inline 1,7); resto do `Maxwell3D`
  ~4,8 ms. Fora do trabalho: giro do laço 3,6 ms e `Park` esperando o R 1,5 ms.
- **O que pode mudar de lado (hipótese):** o dispatch de compute e o upload inline postados ao R (o C2-5 de 32.136, que o
  codador recusou sem desenho: pede o retrato do estado do compute e a ordem do cache de buffers entre E e R), ~3,4 ms;
  o resíduo de captura e de empacotamento, 1,5 a 3 ms. A metade de buffers do draw fica no E, como na referência.
- **Condições para virar quadro:** a F cabe em ~17 ms sem esperas (as políticas SL servem aqui) e E e R deixam de se
  esperar (`Park`, `CatchUpRender` em upload, compute e leitura de lista).
- **Antes de desenhar:** um perfil de CPU do Combo no build atual diria quanto a camada 2 já tirou; sem ele os números
  acima são de antes dela. Não pedido ao usuário agora.

### 32.162 Onde está o trabalho do E na Base, pelo perfil sem stats, e o lote de cortes (planejador, 2026-11-23; perfil `095547`, `99a68c06`; levantamento por subagente, tabelas conferidas contra `critical-path-study.md` 8.2)

Medido numa partida, amostragem de 1 ms, 12.211 amostras da `GPUBack` em 16,3 s; ruído ~±0,1 ms por balde. O JSON poda
a árvore em 0,5% da thread: metade do tempo próprio está em folhas podadas e entra no balde do pai.

- **E na Base: 27,1 ms de CPU por quadro, dos quais 3,2 são giro do laço** (`GpuSplit::BackLoopImpl` em `Pause`: espera,
  não trabalho). Trabalho de verdade ~23,8 ms: preparar draw 12,6 (buffers 3,3; texturas e views 3,1; uniformes 1,6;
  pipeline 0,8; descritores 0,8; clear 0,7; resto 2,2), registradores e macros 3,6, compute 3,2, query e sync 2,2,
  alocação e cópia 1,6, gravação Vulkan 0,2. Nenhuma função passa de 1,0 ms de tempo próprio.
- **Combo:** E com registradores 4,4, draw 10,1 (3,4 são captura e empacotamento para o R), compute 3,7, giro 3,7,
  `Park` 1,3. **R: 10,3 ms de giro em ~21 de CPU**, draw 7,9.
- **Candidatos parados, conferidos no código** (teto no E; "realista" é hipótese): **P-4, escritas de macro em bloco**
  (`GpuSplit::MacroWrite` ainda manda uma entrada por escrita): teto 2,9, realista 1,0 a 1,5. E7 (LRU de imagem) 0,3 a
  0,5. DT 0,2 a 0,4. CQ3 0,1 a 0,2. FA 0,1 a 0,3: **retirada** da premissa de ~2% de 2026-11-15 (nenhum nó de alocação
  passa de 0,5% no E). CQ1, E1 a E6: feitos ou invisíveis.
- **Fora da lista:** contadores de query por draw (`ProcessQueryGet` 1,0, `StartCounter` 0,4 chamado em todo draw,
  `SyncWrites` 0,3 com dois `std::vector` por pacote): realista 0,4 a 0,8. `RasterizerVulkan::FlushRegion` em toda
  leitura de memória de macro (duas travas): 0,2 a 0,3. `GpuToCpuAddress` 0,6 e `TouchBuffer` 0,4, pulverizados: 0,3 a
  0,5. Imagem criada por quadro no `Clear`: 0,2 a 0,4 (causa em hipótese). Cópia de UBO por draw 1,8: o `keep` já não rendeu.
- **Leitura.** A soma central é ~2 ms por quadro e a otimista ~3,5: nenhum item passa sozinho do ruído de uma partida
  (1,5 ms). Entram como lote, medido pelo perfil e por uma partida do conjunto; o P-4 primeiro, por ser o maior e por
  cortar também entradas enviadas pela Frente.
- **O que derrubaria:** o quadro não acompanhar o corte (o E já espera a Frente ~9 a 12 ms por quadro, giro incluído:
  cortar trabalho do E pode só virar mais espera).

### 32.167 A divisão entre Trás e Render volta à mesa; QR-1 entregue (planejador, 2026-11-24; ETLs em `docs/logs/2026-11-23-cv-40bfb48/`; QR-1 `eaf8fa02`..`a5afd98a`, merge `30a517d3`)

**Retirada de 32.160, parte 1** ("a divisão do draw já é igual à da referência; mover trabalho do E para o R é artefato
de contabilidade"). Era leitura de código, sem medida por thread. Medido agora, ms por quadro: Fritchii v6.2 na CPU,
frente 15,5, trás 15,3, render 16,0, e dormindo 1,0, 2,2 e 1,5; nós com `combo-sl`, na CPU 21,3, 28,2 e 19,9, com a trás
em 24 a 25 de trabalho e a render em ~10 (overlay). **São duas coisas ao mesmo tempo, espera e divisão; o BAL só mexeu
na espera e empatou (32.166).** O alvo de 32.159 (trás ~17, render ~16) volta a valer.

**Espera: QR-1, `qmd_read` (`entregue`, desligado, sem build do Windows).** Pilha medida do sono da trás (~7 por quadro,
~5 ms): `KeplerCompute::ProcessNativeMethod` no `0x107` grava o QMD inline com `AccelerateInlineToMemory` e o relê pelo
caminho coerente, que baixa da GPU com `Scheduler::Finish`. Modos: `flush` (padrão), `inline` (essa releitura vem dos
registradores; exato por construção), `direct` (mais as outras leituras sem flush; relaxado), `verify` (compara por
escopo). Linha `QMD reads (qmd_read, QR-1)`. Perfis `qmdi`, `qmd`, `qmdv`.

**Divisão: comparar por função, com nomes.** As amostras do `fritchii.exe` saem como endereço na nuvem; a conversão roda
no Windows com os PDBs (`tools/diagsession-json` aceita o `.etl` do kernel: testado aqui sem símbolos, 17.239 amostras
em 2,1 s). **Marca de decisão, antes de medir:** a lista tem de explicar pelo menos ~6 ms da diferença da trás; se as
primeiras linhas não chegarem a isso, a diferença é de configuração (o modo LEAN e a busca de pipeline na trás, lá) e
testa-se a configuração direto, sem mais desenho.

**Primeiro candidato, sem código:** `macro_on_back=on` (padrão) roda as macros 3D na trás e ainda bloqueia o tipo draw
do SL-5 (`Maxwell3D::FrontTakeListDraw`, saída `MacroOnBack`). Teste: `combo-sl` contra `combo-sl mob0`, lido no overlay
por thread. Ressalva: a Frente passa a carregar esse trabalho e pode virar ela o limite; `macro_on_back=on` valeu −3,2 ms
quando entrou, sem a render ligada.

### 32.168 A trás do Fritchii v6.2 por função (planejador, 2026-11-24; ETL do usuário, 2,1 s, 120 quadros; símbolos do PDB público da v6.2, 4.819 amostras resolvidas e 4 não; `docs/logs/2026-11-23-cv-40bfb48/anexo-perfil-por-funcao-fritchii-v62.txt`)

Amostragem de 1 ms; ~1.850 amostras por thread, então ±0,1 ms por linha. Tempo inclusivo, ms por quadro de 17,5 ms.

| Thread dele | Na CPU | O que faz |
| --- | --- | --- |
| Trás | 15,4 | `GpuSplit::Execute` 14,0: `Maxwell3D::CallMethod` 9,2, do qual `RasterizerVulkan::Draw` 7,9 (`OneFollowerDraw::FillRing` 6,6, `MemStage::FillDrawHere` 5,3); compute 1,9 (`NativeQmdScheduler::Signal` 1,8); `ApplyPairs` 0,5 e `CallConstBufferWords` 0,5; giro do laço ~1,0 |
| Render | 16,0 | `RenderMain` 15,1, mas `PlayDraw` só 4,7 (`PrepareDraw` 4,4), clears e queries ~2: **o resto, ~7 a 8 ms, é giro** |
| Frente | 15,1 | `DmaPusher::Step` 12,2: `FrontCallMultiMethod` 6,0, **macros na Frente** (`FrontRunMacroFeatures` 3,1), `FrontDmaRead` 3,0, `GpuSplit::WaitFor` 2,5 |

- **A render deles não trabalha mais que a nossa** (~7 a 8 ms contra ~10): "render 15,8" no overlay deles é CPU com giro.
  **A diferença é a trás: ~14,4 ms de trabalho lá contra 24 a 25 aqui.**
- **Contra os nossos baldes do Combo (32.162, perfil `100521`, build antigo, de antes da camada 2):** draw 10,1 aqui contra
  7,9 lá; registradores e macros 4,4 contra ~2 (lá as macros 3D rodam na Frente); compute 3,7 contra 1,9; mais `Park` 1,3
  e query, sync e alocação (~4) aqui. Os três primeiros somam ~6,4 ms: **passa a marca de decisão de 32.167**, com a
  ressalva de que o nosso lado é de um build antigo. Falta o nosso ETL de hoje com símbolos para fechar a tabela.
- **Não é uma função só:** a diferença está espalhada por draw, registradores e compute, como em 32.162.
- **Há código por título lá:** `OotMacros::Detail::E02` e `OotFrontContext` na Frente (macros do Ocarina compiladas à mão).
  Não se copia (`AGENTS.md` 4); o que vale é a forma geral, as macros na Frente.
- **Reforça o teste `mob0`** (`macro_on_back=off`) de 32.167.


### 32.169 Leitura da rodada de 32.167: `inline` empata, `mob0` piora, e a releitura do QMD baixa a página, não o QMD (planejador, 2026-11-24; `aece14ca`, `Release` em todos os `.info`; `docs/logs/2026-11-24-qr1-aece14c/`; uma partida por braço, Ocarina na sacada)

Overlay por thread, ms por quadro, trabalho (+giro):

| Braço | Quadro | Frente | Trás | Render |
| --- | --- | --- | --- | --- |
| `combo-sl`, controle de ontem (`eda23223`, 32.166) | 37,6 | 15,3 (+8,0) | 25,1 (+3,8) | 10,9 (+10,6) |
| `combo-sl` de hoje (`070857`), **sob captura do Concurrency Visualizer** | 37,0 a 41,7 | 13,4 a 16,2 | 23,4 a 26,1 | 9,6 a 10,7 |
| `combo-sl qmdi` (`070033`) | 37,2 | 14,5 (+7,5) | 24,4 (+4,2) | 10,0 (+10,2) |
| `combo-sl mob0` (`070255`; `065725` igual) | 47,6 a 55,5 | 15,3 (+10,8) | 24,1 (+5,4) | 10,5 (+15,0) |
| `medio combo-sl qmdv` (`070456`) | 38,9 | 13,9 (+7,8) | 24,5 (+3,8) | 10,9 (+10,0) |

- **`qmd_read=inline`: não foi demonstrado ganho** (37,2 contra 37,6 de ontem; o controle de hoje rodou sob captura e não
  serve de par). A trás fica fora da CPU o mesmo tanto (~8,6 ms por quadro nos dois).
- **`verify`: zero diferenças nos dois escopos**, 21 janelas, ~7.300 leituras/s no inline e ~1.180/s no outro. E **a
  região lida nunca está marcada como escrita pela GPU (0/s nos dois)**, com `Finish` a 290/s e 185 ms/s (~7 ms por
  quadro) na mesma partida.
- **Por quê (verificado no código):** `MemoryManager::ReadBlock` chama `FlushRegion`, e o download do cache de buffers
  anda por página de 4 KiB (`MemoryTracker::ForEachDownloadRangeAndClear`, `word_manager.h`); `DownloadBufferMemory`
  baixa todo intervalo escrito pela GPU nessas páginas. O contador pergunta pelos 256 bytes exatos
  (`IsRegionGpuModified`). **A releitura paga o download dos vizinhos de página, nunca do QMD.**
- **Hipótese para o empate do `inline`:** a página segue suja e a leitura seguinte do outro escopo (ainda com flush)
  paga o mesmo `Finish`. Sem contagem de `Finish` no braço `qmdi` (rodou sem stats), é hipótese. **Decide o `direct`**
  (`qmd`), liberado pelo `verify` zerado: com ele, `Finish` tem de cair; se ficar em ~290/s, vem de outro leitor e o
  QR-1 sai. Se render, a forma a promover é exata e geral: não baixar quando os bytes pedidos não estão no conjunto
  escrito pela GPU.
- **`macro_on_back=off` no Combo: +10 a +18 ms, descartado.** O trabalho da trás não cai (24,1 contra 24,4) e o da Frente
  sobe 0,8: executar as macros custa menos de 1 ms; os "registradores e macros 4,4" de 32.168 são aplicar as escritas,
  que ficam na trás de qualquer forma. O que sobe é giro (frente +3,3, render +4,8). Macros na Frente, na forma de hoje,
  não é a divisão que falta.
- **Captura nova para o perfil por função:** `vibeden_2026-11-24_070836` (kernel 99 MB), de `combo-sl` neste build. O
  usuário não conseguiu converter no Windows (sem a mensagem de erro); o PDB de `aece14ca` vale enquanto não houver
  outro `all`.

### 32.170 Leitura da rodada de 32.169: `inline` zera o `Finish` sozinho e o quadro não muda; a espera foi para a Frente (planejador, 2026-11-24; `aece14ca`, `Release` nos quatro `.info`; `docs/logs/2026-11-24-qr1-aece14c/`; uma partida por braço)

| Braço | Quadro (overlay) | `Finish` da trás | Trás ociosa | Frente dormindo em canal suspenso | Submits |
| --- | --- | --- | --- | --- | --- |
| `combo-sl` (`073052`) | 38,0 ms médio (janelas de 33,3 a 38,5) | sem stats | | | |
| `combo-sl qmd` (`073237`) | 36,5 ms médio (35,7 a 40,0) | sem stats | | | |
| `medio combo-sl qmdv` (`070456`, 32.169) | 38,9 | 285/s, 194 ms/s | 10,4% | 56 ms/s | 1.727/s |
| `medio combo-sl qmdi` (`073405`) | 34,5 a 35,7 | 0,5 a 2/s | 26,3% | 207 ms/s | 1.326/s |
| `medio combo-sl qmd` (`073538`) | 37,0 a 38,5 | 0,5 a 3/s | 27,4% | 223 ms/s | 1.249/s |

- **Retirada da hipótese de 32.169** ("com `inline`, a leitura do outro escopo paga o mesmo `Finish`"): o `inline` sozinho leva
  o `Finish` de ~290/s a ~1/s. O `direct` não acrescenta nada medido; o modo relaxado não é preciso.
- **Não foi demonstrado ganho de quadro** (36,5 contra 38,0 ms, com janelas que variam 5 ms dentro de uma partida). **A
  espera mudou de lugar pela terceira vez** (32.157): a trás deixou de dormir no `Finish` e passou a ficar ociosa; a Frente
  passou a dormir ~8 ms por quadro em canal suspenso, à espera do release que o SL-2 pousa atrás de um fence
  (`Release landing (SL-2)`: 1.748 releases/s atrás de fence próprio, **1,33 ms em média do release ao pouso**; 587
  acquires nativos suspensos por segundo). Antes, o `Finish` da trás adiantava esses pousos de carona.
- **Ninguém está saturado:** Frente 54% ocupada, 24% esperando dreno, 22% dormindo em canal suspenso; trás 73% ocupada.
  O quadro é a cadeia Frente → trás → GPU → Frente, ~22 voltas por quadro.
- **Próximo teste, sem código (hipótese):** com o `Finish` fora, o pouso `at-once` (padrão; o release pousa quando a trás
  o roda) deixa de ter espera de GPU no caminho. Braços: `pin combo ind qmdi` e `pin combo ind sl134 qmdi` (SL-1, 3 e 4
  sem o SL-2) contra `combo-sl qmdi`. Derruba: quadro igual com a Frente esperando dreno no lugar do canal suspenso.
- **QR-1 fica no `dev`, desligado, até esse teste**: sozinho não rende, mas é a condição dele. Os perfis `qmd`, `qmdv` e
  `mob0` saíram do script.

### 32.171 A nossa trás por função em `aece14ca`, contra o Fritchii v6.2 (planejador, 2026-11-24; captura do usuário de `combo-sl`, 2,05 s, ~52 quadros, 14.206 amostras, PDB casado; `perfil-cpu-20261124-070857_Main_combo-sl_aece14c.json.gz` na pasta da rodada)

ms por quadro, inclusivo; o nosso lado tem ±5% (o número de quadros da janela vem do overlay) e rodou sob a captura.

| | Fritchii v6.2 (32.168) | Nós |
| --- | --- | --- |
| **Trás na CPU** | 15,4 | 28,2 |
| giro (laço e espera da render) | ~1,7 | 5,2 (`BackLoopImpl` 3,3; `RenderThread::Channel` 2,0) |
| **Draw** | 7,9 | 10,3 |
| · metade de buffers (`MemStage::FillDrawHere` lá; `ConfigureSplitImpl` aqui) | 5,3 | 5,3 |
| · handles e pacote para a render | ~1 | 3,4 (`CaptureHandles` 1,35; `RenderViewState::Fill` 1,32; `TryPostDraw` próprio 0,72) |
| · busca do pipeline | 0,6 | 0,6 |
| **Compute** | 1,9 | 4,7 (dispatch 1,75 contra 1,04 lá; upload inline 1,56; report com fence 0,74) |
| **3D fora do draw** | 2,3 | 4,1 (query 1,16 contra 0,46; uniformes 1,18; `CatchUpRender` em reset e idle 0,45) |
| **Render: tocar os draws** | 4,7 | 8,9 (`ConfigureImpl` 7,05 contra 2,8 lá) |
| giro da render | ~7,6 | 9,75 |
| **Frente na CPU** | 15,1 | 21,4 (`WaitForBack` 7,0 de giro) |

- **A marca de decisão de 32.167 passa com o build de hoje:** trabalho da trás ~22,2 contra ~13,7 ms (CPU menos o giro e, aqui, ~0,8 de
  custo da própria captura; 8,5 de diferença);
  draw 2,4, compute 2,8 e 3D fora do draw 1,8 explicam 7,0.
- **A forma da divisão do draw é a mesma** (buffers na trás, pipeline e imagens na render): a parte de 32.160 retirada em
  32.167 estava certa na forma e errada no custo. A diferença do draw na trás é o que se paga para **entregar** o draw à
  render (handles e pacote, 3,4 contra ~1), não uma etapa que falte mover.
- **A render também custa o dobro por draw** (8,9 contra 4,7), mas gira 9,75 ms: não limita hoje.
- **`CatchUpRender` soma 1,9 ms por quadro na trás** (giro esperando a render em leitura de macro, reset de contador,
  upload inline, idle), fora do draw.
- **Ordem:** primeiro a espera (32.170: sem ela nenhum corte de trabalho virou quadro, como o P-4); depois, por tamanho,
  compute (2,8), entrega do draw (2,4), 3D fora do draw (1,8). Desenho de cada um só depois do teste de 32.170.

### 32.172 O par de 32.170 (ajuste 1 da outra sessão): sem o pouso `fenced` do SL-2 o quadro cai ~1 ms (2026-11-24; `52a8d3af`, `Release`; `docs/logs/2026-11-24-par-sl134-52a8d3a/`; duas partidas por braço, alternadas, dirigidas pelo agente pelo servidor de depuração, `debug-server.md`)

Ocarina na sacada, câmera erguida até o ponto de FPS mais baixo (direcional direito para cima 8 e 3 quadros a partir da
vista do load; mesma vista dos prints arquivados de `824fb44`), sem stats. Medida: `frame_times` de 60 s (intervalo
entre presents do vi2), 5 s depois de parar a câmera. **Não se compara em absoluto** com o overlay das rodadas
anteriores (outra grandeza e outra vista; 32.170 deu 38,0 ms no overlay para `combo-sl`).

| Braço | Partidas (ordem) | Média | p50 | p99 | Máximo |
| --- | --- | --- | --- | --- | --- |
| `combo-sl qmdi` | 1 e 3 | 42,6 e 43,2 ms | 42,4 e 43,0 | 49,0 e 49,0 | 56 e 64 |
| `pin combo ind sl134 qmdi` | 2 e 4 | 42,1 e 41,8 ms | 41,9 e 41,5 | 48,8 e 48,9 | **154 e 165** |

- **Medido:** sem o SL-2 o quadro fica ~1,0 ms menor (42,9 contra 41,9 ms de média dos braços; 2,3%), nos dois pares
  (0,55 e 1,39 ms). O ruído dentro do braço é de 0,3 a 0,6 ms: a diferença é real, mas pequena.
- **Novo sem o SL-2:** um engasgo de ~150 ms por minuto, nas duas partidas; com o SL-2 o máximo fica em 64 ms. Hipótese
  sem evidência sobre a causa.
- **Não se sabe para onde foi a espera:** os braços `medio` de 32.170 (`Finish`, canal suspenso, drenos) não rodaram. O
  critério de derrubada de 32.170 (quadro igual, com a Frente esperando dreno) não foi testado; o quadro não ficou igual.
- **O que derrubaria:** um terceiro par na mesma sessão invertendo a ordem e sem a diferença.

### 32.173 Os braços `medio` do par: sem o SL-2 a Frente deixa de dormir em canal suspenso e passa a esperar no dreno de acquire nativo (2026-11-24; `52a8d3af`; mesma pasta de logs; uma partida por braço, mesma vista e roteiro de 32.172)

Média dos 5 últimos relatórios da cena (sem o derradeiro); ms de espera da Frente por segundo de relógio.

| | `medio combo-sl qmdi` (`205307`) | `medio pin combo ind sl134 qmdi` (`205534`) |
| --- | --- | --- |
| Quadro (`FrameStats`, médio) | 42,8 ms | 41,8 ms |
| Frente dormindo em canal suspenso | 238 ms/s | **0** |
| Dreno: acquire nativo | 6 ms/s | **82 ms/s** |
| Dreno: acquire de semáforo | 195 ms/s | 186 ms/s |
| Dreno: corte de lista | 113 ms/s | 96 ms/s |
| Dreno: lista escrita pela GPU | 78 ms/s | 6 ms/s |
| `Finish` da trás | ~1/s | 0 |
| Submits | 1.195/s | 842/s |
| Giro: Frente / trás / render (% do quadro) | 18,3 / 10,3 / 26,5 | 12,3 / 7,0 / 25,7 |
| `[ThreadBudget]`: Frente / trás / render (ms) | ~16 / ~28,5 / ~12 | ~16 / ~26,6 / ~12 |

- **Medido (uma partida por braço):** sem o SL-2 somem os 238 ms/s de sono em canal suspenso; o dreno de acquire
  nativo sobe 76 ms/s; o da lista escrita pela GPU cai 72; os submits caem 30%; a trás trabalha ~2 ms a menos por
  quadro. O quadro cai 1 ms (32.172).
- **O critério de derrubada de 32.170 bateu em parte:** a espera da Frente mudou de lugar pela quarta vez (agora o
  acquire nativo), e o quadro quase não mudou. A soma das esperas medidas caiu, mas a cadeia segue com a Frente
  esperando a GPU em 360 ms/s de drenos: o que limita é a ida e volta Frente → trás → GPU, não um ponto só.
- **O engasgo sem o SL-2 é a Frente sem comando do jogo (planejador, 2026-11-25; `205534`, uma partida):** na janela
  seguinte à do quadro de 168,7 ms, `front waiting for guest submissions` marca 33,4 ms/s, ~134 ms em 4 s, o excesso do
  quadro; nas vizinhas, 0,5 a 3,4 ms/s, e com o SL-2 é 0 em todas. Frente, trás e GPU ficaram ociosas: quem parou foi
  o jogo. **Hipótese:** ele esperava algo que o emulador lhe deve (syncpoint ou evento de fence) e que só chegou por
  tempo esgotado. Sem compilação de shader nem `Finish` relevante no trecho.

### 32.174 Ordem aprovada: tirar trabalho da trás em três passos, a espera por último (usuário, 2026-11-25; proposta trazida pelo usuário, parecer do planejador; substitui a ordem de 32.171)

**Por quê:** quatro rodadas atacando a espera (SL, BAL, QR-1, o par sem o SL-2) só a mudaram de lugar (32.157, 32.170,
32.173). A trás é a thread que limita e o custo de cada drenagem cresce com a fila dela (relato da proposta: 163, 40 e
11 µs por drenagem conforme a fila encolhe; não conferido aqui). **Meta (hipótese):** quadro de 37 para 20 a 24 ms, com a
trás de ~24 para 15 a 16 ms de trabalho e de ~8,6 para ~2 ms parada.

| Passo | O quê | Tira da trás (perfil de 32.171) | Passa ao próximo quando |
| --- | --- | --- | --- |
| 1 | Queries, reports, resets de contador e criação de fence fora da trás (para a render) ou baratos; inclui agrupar o fence por release do SL-2 (`SignalFenceBehind`) | ~3 ms | trabalho da trás −2,5 ms ou mais; balde de query da trás ≤ 0,5 ms no perfil |
| 2 | Menos escrita chegando à trás: (a) filtrar na Frente a escrita que repete o valor presente; escrita de uniforme, registrador e macro mais barata; (b) upload inline fora da trás | ~3 ms | trás −2,5 ms ou mais |
| 3 | Preparo do draw numa passada: vista para a render, captura de handles e busca de pipeline juntos | ~2 ms | trás em 16 a 17 ms de trabalho |
| 4 | O revezamento Frente e trás: cortes de lista (SL-5 de draw com `macro_on_back=on`) e drenagens de acquire só até a posição do release | trás parada de ~8,6 para ~2 ms | quadro ≤ 24 ms |

- **Base fixa: `combo-sl` com `qmd_read=inline`.** O par de 32.172 mediu a base sem o SL-2: ~1 ms a menos, com um
  engasgo de ~150 ms por minuto sem causa; não paga a troca. O `inline` é exato e fica.
- **Medida de cada passo, um passo por build:** duas partidas por braço, alternadas, sem stats (roteiro e vista de
  32.172, `debug-server.md`); e um perfil por função, convertido antes do `all` seguinte (o PDB tem de ser o do build
  medido), para conferir que o balde certo encolheu.
- **Derruba a ordem:** um passo que tira 2,5 ms ou mais do trabalho da trás sem o quadro cair. Então o passo 4 sobe.
- **Vigiar a render** (ajuste do planejador): ela gira 9,75 ms, mas toca os draws em 8,9 contra 4,7 lá, e os passos 1 e
  2 jogam trabalho nela. Giro da render abaixo de ~3 ms: o corte seguinte é nela.
- **O passo 2 mede (a) e (b) separados, (a) primeiro** (ajuste do planejador): o filtro é localizado; o upload inline
  mexe no dono da escrita e na ordem com o compute que a lê.
- **Fora até o passo 4:** política nova de sincronização, PGO e compilador, `macro_on_back=off`, `qmd_read=direct`.
- **Da referência, a forma:** o código por título dela não entra (`AGENTS.md` 4).
- **Classe:** cada passo entra como experimento atrás de política, desligado (`AGENTS.md` 4.1); promoção com desenho e
  revisão depois da medida.

### 32.175 Relato: passo 1 de 32.174, fences dos releases do SL-2 em lote e reports com fence para a render (`report_fences`) (codador, 2026-11-25; `704a6a19..a562eefd`)

```text
Item: SP passo 1 (32.174). Commits: `704a6a19..a562eefd` (2 commits). Relato: `draw-path-plan.md` 32.175.
Harnesses: query-publication `fence.sh`: 19 casos / 200 asserções, -O2, ASan+UBSan e TSan, ordem declarada e sementes 11 e 12;
  policy-harness: 113 casos / 2.413 asserções, -O2 e ASan+UBSan, ordem declarada e sementes, mais os processos isolados;
  frame-stats-harness: 521 casos / 1.347.450 asserções, -O2, TSan e ASan+UBSan; back-stats-harness: 47 casos / 1.273
  asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12.
Mutações: 7 de 7 derrubadas por asserção (fence_manager.h 5, PostsQuery 1, projeção da política 1); controle 0 de 3 casos
  `[batched]`, 0 de 69 `[render-view]`.
msvc-check: `704a6a19`, 10 arquivos: 9 conferidos com 0 achados; 31 no `fence_manager_deferred.cpp` (parcial, só do harness com stubs).
Não compilou na nuvem: `vk_rasterizer.cpp`/`.h`, `back_thread_stats.cpp` (só a sintaxe do msvc-check).
Só o Windows confirma: o mecanismo inteiro (fence por lote, posto na render, espera da Frente), a imagem e o ganho na trás.
Custo esperado: com `own`, um teste de bool por fence da trás e `CarriedOp` de 32 para 48 bytes.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Política `report_fences`** (`own` padrão, `batched`, `posted`): só age com `release_landing=fenced` e `render_thread=on`;
  fora disso `[ReportFences] ... is inactive`. Linha `Release fences (report_fences=...)` (split, `medium`): releases no lote
  por segundo, fences que cobriram lote e releases por fence, os que a trás pôs no lote ela mesma, reports com fence postos na
  render, e os flushes da trás por motivo (anel seco, dreno da Frente, teto de 32, já coberto). Perfis `rfb` e `rfp`.
- **O que saiu da trás:** com `batched`, o fence próprio de cada release (`SignalFenceBehind` -> `SignalFenceBatched`); com
  `posted`, também o `CatchUpRender` e o `CounterReportAt` do report payload ou samples com fence (`TryPostQuery`, carregado no
  próximo pacote): 3D (`Query`), compute (`NativeQmdScheduler` -> `QueryAtDevice`), puller (`PublishRelease`). A render só
  junta a operação ao lote; **o fence continua só na trás**, com a render alcançada (`FlushBatchedFences`): fence na render
  faria `CommitAsyncFlushes` gravar downloads de draws que a trás já preparou e a render ainda não gravou.
- **Ficou na trás (fora desta entrega):** `TryPostQuery` dos samples (`TryReserveQuery` 0,48 ms, `WfiSyncPages::Note`
  0,13); `ResetCounter` de tipo que não é samples e o recusado pelo orçamento (`CatchUpRender`); `SignalSyncPoint` (fence
  próprio, cobre o lote); `WaitForIdle`; o payload sem fence (`PublishEarly`, escrito na hora). O balde de query da trás
  não chega a 0,5 ms só com isto (hipótese: sobra ~0,7 ms dos samples).
- **Lacuna decidida, thread:** a Frente espera `fence_batch.pending` (como os carregados) em `WaitRenderAtFrontDrain`; a
  trás o limpa ao fazer o fence no anel seco ou quando a Frente pede (`FlushCarriedOnBack`). Invariante: a trás nunca dorme
  com lote sem fence.
- **Lacuna decidida, publicação:** o report posto leva o escopo de `AcquireAnswer::publishing` da trás no aceite e a render o
  restaura em `RunCarried`; por isso `CarriedOp` foi de 32 para 48 bytes (o teste de tamanho BC1-D5 mudou para 392).
- **Riscos para a rodada:** (1) o pouso de um release espera os downloads até o fim do lote, não só até ele (mais
  conservador, mais tarde); (2) menos `Flush` do scheduler por fence: a GPU pode começar depois; (3) leitura de macro de
  palavra de semáforo posta: `macro_query_reads=stale` a responde sem alcançar a render (valor velho declarado), `exact`
  alcança; (4) WFI: o report posto passa pela render antes do WFI posto, na ordem do anel; (5) ordem do SL-2: as operações
  entram no lote na ordem do fluxo (a render toca na ordem, a trás só depois de alcançá-la) e rodam na ordem depois do fence.
- **Rodada do Windows:** `combo-sl qmdi rfb` e `rfp` contra `combo-sl qmdi` (roteiro de 32.172); releases por fence e
  flushes por motivo; `E caught R up by entry` (`query`, `signal fence`); o tempo até o pouso em `Release landing (SL-2)`;
  engasgo ou canal suspenso preso (lote sem fence); a imagem; no perfil, `FenceManager` e `Query` na trás.
