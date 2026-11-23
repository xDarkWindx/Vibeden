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
| SP | pipeline sem parada global e Trás mais leve | Plano SL do estudo `critical-path-study.md` 8: **SL-1 a SL-4 e a parte de compute do SL-5 `entregue`** como políticas desligadas (32.149 a 32.153); falta a rodada do Windows. Falta no SL-5 o tipo draw. `posted`, `direct` e SP-T `retirado` | 32.116 a 32.153; `critical-path-study.md` 8 |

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

### 32.131 SP-T retirado: leitura da partida `181128` e do parecer 32.130 (planejador, 2026-11-22; sobre `558694d8`)

- **Medido (`181128`, `2a7dfb7b`, Base parada, janela 55 a 75 s, 27,1 FPS; `logs/2026-11-22-fatia-censo-2a7dfb7/`).**
  130 esperas forçadas por segundo, 1,08 ms cada: **139 ms/s, 5,1 ms por quadro**. A próxima leitura de palavra vem
  10 µs depois (p95 16 µs) e o E consome 0,15 ms/s nesse intervalo: fatia de 1,3 ms/s, 0,05 ms por quadro.
- **O que a medida vale.** Esses 10 µs são o poll da mesma submissão, que o desenho pularia (32.130 SP-T-D3): o número
  sozinho não é teto do desenho. Quem fecha a questão é o próprio 32.130: a chamada adiada de fim de lista, enviada
  quando o `Step` para no acquire, já é portão, e só a escrita escalar que entra no `method_sink` passa antes da
  entrega. O E não recebe draw, dispatch nem consumo do sink com o marcador aberto.
- **Decisão: SP-T `retirado`.** SP-T-B1 de 32.130 procede e não ganha delta: com as guardas que a segurança exige, o
  passo não alimenta o E, e é o E com fome o que ele atacava. O que o retomaria: uma prova por efeito que libere draw
  ou dispatch antes da entrega, que é o desenho parado de 1A (32.117).
- **O que fica de útil.** A espera forçada custa 5,1 ms por quadro, mais do que os 3,5 ms do teste com `idle`. A linha
  `Forced fence wait slice` fica como contador dessa espera.
- **Próxima medida, NAF-M (sem mudar comportamento; classe localizada).** Em cada espera forçada, na thread de fences:
  quanto tempo passa entre a conclusão do último fence que já estava na fila antes do marcador e a conclusão do
  marcador, e se o fence do marcador era real ou stub. É a parte da espera que existe só porque o marcador fecha um
  lote novo no fim da fila. Se ela for 1,5 ms por quadro ou mais, cabe um desenho pequeno: esperar só o que já estava
  comitado, com a Frente bloqueada como hoje (sem concorrência nova), e conferir a imagem. Abaixo disso, a espera
  forçada só cai com 1A.

### 32.136 SP camada 2: a Trás mais leve com a Render ligada — rascunho de desenho (planejador, 2026-11-22; sobre `604db688`)

Rascunho para a rodada única de revisão. Tudo aqui age só com `render_thread=on`, que segue opt-in: o padrão não muda.
O mapa do código foi levantado por subagente e conferido por amostra (`vk_rasterizer.cpp` `RenderViewState::Fill`,
`AccelerateInlineToMemory`, `DispatchCompute`; `vk_graphics_pipeline.cpp` `ConfigureSplitImpl`; `render_view.h` `Seal`).

#### 1. O que a divisão faz hoje (medido, perfis sem stats de `99a68c0`, por quadro)

| | Base (`095547`) | Combo (`100521`) |
| --- | ---: | ---: |
| Draws no E | 13,4 ms (`DrawDirect`) | 10,7 ms (`TryPostDraw`) |
| Draws no R | — | 9,2 ms (`PlayDraw`) |
| E, trabalho | ~23,9 ms | ~22,3 ms |
| E fora da CPU | 9,0 ms | 12,3 ms |
| Quadro | 36 a 37 ms | 39,5 ms |

- **A divisão acrescenta 6,5 ms de CPU de draw e tira 2,7 ms do E.** O lado de buffers não saiu do E (4,9 ms na Base;
  5,8 ms no Combo, com o prólogo) e não sai na referência; o que o E ganhou de novo foram ~3,3 ms de captura, cópia da visão e contabilidade.
- **O R sobra:** trabalha ~10,8 ms por quadro e gira o resto; com stats fica 74% ocioso (`095246`).
- **A fome do E é maior no Combo** (+2,8 a +3,3 ms): cada dreno da Frente espera também o R
  (`RenderThread::WaitForRenderAtDrain`), e a palavra de um report só pousa quando o R o toca.

#### 2. Retirada

A faixa "18 a 22 ms" de 32.116 para a camada 2 cai. O teto de 10,6 ms da Etapa 0 supunha tirar do E toda a gravação
de draw; o lado de buffers (4,9 ms), a busca de pipeline (0,7 ms) e a avaliação de handles ficam no E, como no
Fritchii. O que a camada 2 pode tirar do E são ~5 ms. Sozinha ela leva o Combo a ~34 ms, perto da Base de hoje; o
resto da distância é fome do E (camada 1).

#### 3. Itens, do mais barato ao mais arriscado

| Item | O que muda | Tira do E | Classe | A referência faz? |
| --- | --- | ---: | --- | --- |
| C2-1 | O E entra direto na metade de buffers, sem o prólogo de `ConfigureImpl`/`ConfigureSplitImpl` | 0,5 a 0,9 ms | localizada | sim (o E nem entra em Configure) |
| C2-2 | Visão enxuta: o pacote deixa de levar os 2.560 B de `shader_stages` por draw e o `raised` que ninguém lê em `on`; vão só as ligações de cbuf que mudaram, e o R guarda as dele | ~1,4 ms (e ~0,3 no R) | contrato | sim (`SpanBinds` só na mudança) |
| C2-3 | Handles em fluxo plano na ordem dos descritores, sem chave de endereço, sem `stable_sort` e sem busca por palavra no R | 0,8 a 1,0 ms (e as buscas no R) | contrato | sim (`FillGraphicsHandleValues`) |
| C2-4 | Upload inline sem alcançar o R: o E escreve a memória e a parte de buffers; a parte de textura, query e pipeline vai postada, ou emprestada só quando a faixa acerta | 0,8 ms e 163 alcances/s | contrato | sim |
| C2-5 | Dispatch postado ao R | até 1,7 ms | contrato | sim (posta ou empresta) |

- **Fica de fora: mover o lado de buffers para o R.** Seria o maior corte (~5,8 ms), mas o R teria de ser dono único
  do cache de buffers, com toda escrita do jogo roteada por ele em ordem; a referência não faz.
- **Riscos por item (do mapa).** C2-2: quem escreve `shader_stages` fora do funil de bind (troca de canal, macro HLE).
  C2-3: E e R têm de concordar na ordem dos descritores; a conferência de tabela escrita pela GPU fica. C2-4: a
  invalidação de textura e de query é do R; comandos de buffer fora de draw têm de ir num pacote. C2-5: escritas de
  storage que o lado de buffers do E e os downloads leem depois.
- **Ordem:** C2-1, C2-2 e C2-3 num lote (o "pacote do draw"), depois C2-4, depois C2-5. Cada um em commit próprio.

#### 4. Medida que acompanha (antes do primeiro item)

**C2-M**, no relatório do R, nível `medium`, sem mudar comportamento: por quadro, o tempo que a Frente espera o R
depois de o E já ter drenado (a parcela do R na fome), e o tempo do E parado em cada alcance por sítio (existe em
parte: `E park sleep by site`; falta o giro). É o que diz se, depois dos itens, vale abrir a sobreposição (seção 6).

#### 5. Saída, previsão e o que derruba

- **Saída:** trabalho do E no Combo de ~22,3 para até 18 ms por quadro (perfil sem stats, mesma conta de 32.116), com
  o R abaixo de 14 ms.
- **Previsto no quadro:** Combo de 39,5 para 33 a 35 ms. É paridade com a Base, não o salto.
- **Derruba:** E do Combo acima de 20 ms depois do lote C2-1 a C2-3; imagem diferente de `render_thread=off`; alarme de
  dono (`owner checks`) diferente de zero.
- **Testes:** os harnesses de `render_view` e de pacote já existentes ganham os casos de cada item (ligação de cbuf
  alterada fora do funil; ordem de descritores trocada entre E e R; upload inline sobre página de textura, de query e
  de shader; dispatch que escreve o que o draw seguinte lê), cada um com a mutação que o derruba.

#### 6. O que a camada 2 não resolve (e de quem é)

- **A parcela do R na fome (+2,8 a +3,3 ms):** os releases de report são escritos pelo R. A referência os escreve no E
  (`FRITCHII_ONEF_SEM_E`) e a Frente espera só a posição do E. Aqui isso reabre a matriz do SP-B2 (o que a leitura da
  palavra exige), e só entra depois da C2-M.
- **A espera forçada (5,1 ms por quadro):** depende da NAF-M (32.133). A referência não espera o host quando não há
  download pendente (`OneFollowerFenceClean`); o nosso `quiet` nunca pula porque conta fences em voo e queries.
- **O piso da Frente (18,6 ms):** camada 3.

### 32.139 Leitura da NAF-M em `185338`: a espera forçada é toda de fences já na fila (planejador, 2026-11-22; `4abf9cdd`)

- **Medido (Base parada, 48 a 68 s, 26,7 FPS; linha de antes do delta NAF-M-D1).** 123 a 128 esperas/s de 0,99 ms:
  **fences à frente 0,97 ms; cauda depois deles 1 µs (p95 4 µs)**; emissão 8 µs; despertar 9 µs. O marcador é stub em
  100% das esperas: no acquire não atendido não há nada por comitar.
- **Leitura.** A hipótese de 32.131 cai: a espera não existe por causa de um lote novo no fim da fila. Ela é a GPU
  terminando fences reais que já estavam enfileirados. "Esperar só o que já estava comitado" é o que já acontece; o
  desenho pequeno não abre. Os defeitos do diff (32.135) não mudam essa leitura: a cauda é mil vezes menor que a espera.
- **O que sobra para os 5 ms por quadro.** Saber o que esses fences à frente entregam em cada espera. Se uma parte
  das esperas não entrega buffer nem textura (só queries), cabe a regra da referência: não esperar o host quando não
  há download pendente (`OneFollowerFenceClean`). A linha `Acquire fence waits (D5)` já conta isso no nível `full` do
  grupo `split`: **uma partida parada, sem código**, com `EDEN_BACK_THREAD_STATS=2,split`.
- **NAF-M-D1** continua no lote do codador só para a linha ficar correta; não decide mais nada.

### 32.142 Relato: XP-3 C2-1 a C2-4 entregues, C2-5 não (codador, 2026-11-22; verificado no código e nos harnesses, não medido em jogo)

Tudo age só com `render_thread=on` (opt-in); com a política no padrão o caminho é o de antes. Contadores: linha
`Render thread packets (XP-3)` (split, `medium`). Um commit por item.

- **C2-1.** A metade do E de um draw postado entra direto em `ConfigureSplitImpl` sem a checagem de VPRS (que a metade
  do R do mesmo draw faz) e sem preparar o que só o lado de textura lê (`views`, `samplers`, memo de samplers).
- **C2-2.** O pacote leva `shader_stages` inteiro só num seed (primeiro pacote a uma visão, `delta.seed`); nos outros,
  só as ligações de cbuf que mudaram desde o último pacote à mesma visão, comparando com uma sombra no E
  (`RenderViewState::FillStages`), seja quem for que escreveu (funil de bind, troca de canal, macro HLE). O `raised`
  continua (não tirei).
- **C2-3.** As palavras de handle capturadas ficam na ordem em que o E leu (ordem dos descritores): o E não ordena mais; o
  R lê a próxima palavra do fluxo e só ordena uma cópia, uma vez por draw, quando uma leitura sai da ordem (contado).
  Os blocos e registros continuam por chave.
- **C2-4.** Upload inline sobre páginas todas quietas (nenhum cache tem nada nelas, sem remoção de shader pendente, sem a
  comparação das estatísticas) é escrito pelo E sem alcançar o R; o resto alcança como antes.
- **C2-5, não feito.** Postar o dispatch pede um retrato do estado do compute (QMD, registradores, cbufs) e a ordem do
  cache de buffers entre E e R (o E segue gravando uploads de draws depois do dispatch, que o R rodaria depois). Não é
  um mecanismo que dê para portar sem desenho: improvisado, a imagem errada viria do experimento, não da ideia.
  Emprestar (o E parado enquanto o R roda o dispatch) não ganha nada sobre o alcance de hoje. Fica para decisão.
- **Lacunas decididas.**
  1. C2-2: a sombra supõe que cada atualização preenchida é aplicada uma vez e em ordem (verificado nos quatro pares
     `Fill`/`ApplyViewUpdate` de hoje; `WaitForIdle` e `CarriedOnly` não preenchem). Um `Fill` sem aplicação deixaria o R
     com uma ligação velha.
  2. C2-3: a leitura pelo cursor devolve a entrada da posição; uma palavra lida duas vezes pelo E com valores diferentes
     dentro do mesmo draw dá a segunda (antes, a primeira).
  3. C2-4: os bits quietos são lidos antes da escrita; um cache que se arme na mesma página pelo R entre a leitura e a
     escrita veria as palavras novas. `EDEN_INLINE_DEFER` ligado mantém o caminho de antes.
  4. Os contadores do C2-5 (dispatches postados e no E) estão na linha e ficam em zero.

### 32.145 Leitura da rodada do lote XP: `direct` retirado, camada 2 fica, `posted` sem medida própria (planejador, 2026-11-23; `fa696baa`)

Ocarina, sacada, parado, sem stats, uma partida por braço; números lidos do overlay nas capturas do usuário (média do
frametime), não de CSV. Ruído entre dias no mesmo perfil: ~1 ms (Combo 39,5 e 40,7 ms).

| Perfil | Build | Quadro | Imagem |
| --- | --- | ---: | --- |
| Base (`pin`, `keep`) | `3dd39272` | 35,3 ms | certa |
| Combo | `3dd39272` | 40,7 ms | certa |
| Combo, com XP-3 (C2-1 a C2-4) | `fa696baa` | 38,2 ms | certa |
| Base + `acquire_answer=direct` | `fa696baa` | 50,2 ms | folhas, galhos e sombras somem ao girar a câmera |
| Combo + `direct` | `fa696baa` | 51,6 ms | idem |
| Combo + `direct` + `native_acquire_fences=posted` | `fa696baa` | 65,8 ms | idem |

- **XP-2 `acquire_answer=direct`: `retirado`.** Sozinho custa ~15 ms na Base e quebra a imagem. O código sai; o alarme
  de 2 s (32.144) fica. Previsto −1 a −2 ms; medido +15 ms.
- **XP-3 (C2-1 a C2-4): fica, com ganho de 1,3 a 2,5 ms** (previsto ~5 ms no E; o quadro do Combo segue acima da Base).
  Imagem certa. Promoção só se o Combo virar o caminho mais rápido; até lá segue atrás de `render_thread=on`.
- **XP-1 `native_acquire_fences=posted`: sem medida própria.** Só rodou junto com `direct`, onde soma 14 ms. Uma
  partida da Base só com `posted` decide; sem ganho, sai.
- **Retirado:** a previsão do conjunto (Combo em 27 a 31 ms) e a premissa de 32.140 de que a forma da referência cabia
  numa política: no `xFritchx` o pouso dos reports vai à thread de render como operação própria, com as contagens de
  oclusão sincronizadas em buffers (`vk_rasterizer.cpp`, ramo `OneF::PostFenceOn`), não é só deixar de esperar.
  Retirada também a hipótese, dita ao usuário, de que a camada 2 quebrava a imagem.
- **Próximo:** parar de mexer na sincronização e medir o teto de duas ideias que tiram trabalho (32.145 XP-4, no
  pedido do codador): draws cujo estado resolvido repete o do quadro anterior, e palavras de command list repetidas.

### 32.146 Leitura: `posted` sozinho trava; XP-1 retirado (planejador, 2026-11-23; `fa696baa`, `docs/logs/2026-11-22-xp-3dd3927/`)

- **Verificado em dois logs (Base, `posted`, `acquire_answer=noted`, sem stats; o usuário relata três travamentos).** O
  jogo para antes de chegar à cena: 130 e 354 imagens na sessão, silêncio de 18,5 e 22,6 s até o `ForceStop`. O alarme
  de 32.144 disparou 4 e 5 vezes: canais 2, 3 e 5 esperam `== 0x81` (e `== 0x161`) com a palavra uma unidade abaixo;
  o gerente de fences está vazio em tudo (nada em voo, nada por comitar, nenhum release adiado), latch `none`.
- **Leitura.** O release que esses canais esperam não está em fila nenhuma: ou se perdeu no caminho adiado, ou quem
  o emite é o jogo, parado à espera de outra coisa. Não é a causa de 32.144 (slot liberado), que foi corrigida.
- **Decisão: XP-1 `native_acquire_fences=posted` `retirado`; o código sai.** Não chegou a ter medida de quadro; o teto
  conhecido é o de `idle` (3,5 ms na Base, 32.116); duas correções seguidas não o fizeram chegar ao jogo; e a premissa
  caiu em 32.145. O que derrubaria a retirada: o mecanismo inteiro da referência (pouso dos reports na thread de
  render), que é item de desenho próprio, não uma política.
- **Fica:** o alarme `[AcquireAlarm]`, que deu a causa em uma partida.

### 32.148 Leitura do XP-4 e do par do `keep`: os dois tetos caem (planejador, 2026-11-23; `20167ffd`, `docs/logs/2026-11-22-xp-3dd3927/`)

- **Medido (`220805`, Base `pin` e `keep`, stats `medium`, parado, 19 janelas; a linha é estável em todas).** Draws:
  2.690 por quadro, **0,0%** com a assinatura inteira no quadro anterior; por parte: pipeline 98,0%, texturas 53,7%,
  **buffers 0,0%**. Command lists: 8.700 listas e 270 mil palavras por quadro; **33,7%** das palavras em listas
  repetidas; 48,2% das palavras são chamadas de macro. A partida não mede quadro: com os contadores ligados deu 52,6 ms.
- **Decisão: as duas ideias de reaproveitamento caem** (o critério de 32.145 era 70%). O draw nunca se repete porque
  as ligações de buffer mudam todo quadro (endereços); o pipeline repete, mas já vem do cache. A lista repetida cobre
  um terço das palavras. Retirado do `backlog.md`; fica a gravação Vulkan em paralelo.
- **Os contadores saem do código** (`AGENTS.md` 5.7): estão no nível `medium` do grupo `work` e custam ~12 ms por
  quadro com stats, o que estraga qualquer partida com stats daqui em diante. Pedido ao codador.
- **Par do `keep`, sem stats, overlay, uma partida cada:** Base `pin` com `keep` 37,2 ms; sem `keep` 36,9 ms. **Sem
  ganho demonstrado** (a diferença é menor que o ruído de ~1 ms). O +2,5 ms de `220158` era custo da estatística com
  `keep` ligado. `keep` sai dos perfis de medida; a retirada do código vai ao `backlog.md`, e o que a derrubaria é um
  par no Combo.
- **Observação aberta:** a Base sem stats deu 36,9 a 37,2 ms em `20167ffd` contra 35,3 ms em `3dd39272` (mesma noite,
  uma partida cada, overlay ainda assentando). Pode ser ruído ou custo no caminho comum das entregas do XP-3; confere-se
  na próxima rodada, que já mede a Base de controle.

### 32.149 Relato: SL-1 e SL-2 entregues, experimentos desligados (codador, 2026-11-23; verificado no código e nos harnesses, não medido em jogo)

- **SL-1, `front_wake=event`** (`video_core/front_wake.h`; laço da Frente em `gpu_thread.cpp`). Com canal suspenso e fila
  vazia a Frente espera um evento. Acordam-na `ThreadManager::PushCommand` e a escrita que pousa numa palavra esperada com
  valor que atende (`FrontWake::OnLanded`, chamado em `PublishLanded` e `PublishLandedReport`, na trás ou na thread de
  fences). A palavra esperada é registrada na suspensão (`Puller::BeginSuspension`) e sai na retomada. Por 500 us depois do
  último progresso (canal retomado ou comando tirado da fila) a Frente olha de novo a cada 20 us (a escrita da CPU do jogo
  não avisa); depois dorme 500 us de cada vez. Linha `Front wake (SL-1)`.
- **SL-2, `release_landing=fenced`.** (a) Report marcado como fence (`QueryCacheBase::CounterReportAt`) e release de QMD
  com soma (`kepler_compute.cpp`) vão atrás de um fence próprio (`RasterizerInterface::SignalFenceBehind`, que é
  `SignalFence(func, true)`), registrados até pousar; pousam na thread de fences depois do `PopAsyncFlushes` desse fence.
  (b) O acquire não atendido, no acquire e no turno ocioso, troca a espera forçada por `ReleaseFences(false)` e suspende.
  (c) O pouso publica a palavra com o produtor e a posição que a trás teria usado (o `PublishScope` da entrada, levado na
  operação) e acende o latch do SL-1. (d) Com isso o publicado só vale depois do pouso; a nota na fila segue respondendo
  (`MetByQueued`) como já fazia. Linha `Release landing (SL-2)`.
- **Item 3.** Report adiado descartado por `QueryPublication::FinishReport` (`Invalidated`, `Suppressed`) conta em qualquer
  modo e loga `[ReleaseLanding]` quando um canal suspenso espera aquela palavra (precisa do registro do SL-1).
- **Lacunas decididas.**
  1. Thread: a tabela `PublishedWords` passa a ter dois escritores (a trás e, com `fenced`, a thread de fences). Cada valor é
     atômico, mas o par valor e meta (posição, produtor) pode misturar duas escritas; e um pouso atrasado pode sobrescrever
     um valor mais novo que a trás publicou na mesma palavra.
  2. Thread: o escopo de publicação (`AcquireAnswer::publishing`, `thread_local`) é posto e restaurado na thread de fences em
     volta da operação.
  3. Custo: um fence (e o submit que ele pede) por release marcado; o pedido é o mecanismo da referência.
  4. A sondagem de 20 us gira com `yield`, não com espera de hardware nem leitura das palavras: cada volta chama o
     `ResumePending` inteiro (que drena conforme o `acquire_answer`).
  5. `SuspendedWords` guarda até 64 canais; cheia, o canal não acorda a Frente pelo latch (a sondagem ainda o acha). A
     operação de máscara nunca acende o latch.
  6. As duas políticas são independentes no código; o SL-2 sem o SL-1 deixa a Frente no sono de 1 ms (8.5 diz por que só
     valem juntas).
- **Medida:** Base e Combo, com `front_wake=event,release_landing=fenced` e sem. Derruba (8.6): brilho ou vegetação
  diferentes, ganho abaixo de 2,5 ms na Base, canal preso (o `[AcquireAlarm]` diz).

### 32.152 SL-4 e a tabela de palavras publicadas, entregues por subagentes e juntos no `dev` (planejador, 2026-11-23; `e4df0841`, `04182582`, `77f6a649`; relato, não medido em jogo)

- **SL-4, `front_release_notes=all`** (padrão `inline`; `critical-path-study.md` 8.6). Parte A: a Frente anota ao enviar o
  report 3D (`Maxwell3D::FrontNoteReport`) e o semáforo da cópia (`DmaPusher::NoteCopyWrites`). Parte B: a Frente roda o
  escalonador de QMD numa tabela própria (`video_core/front_qmd.h`, `FrontQmdView`; `NativeQmdScheduler` ganhou
  `BeginAttempt`, `Commit`, `Rollback`) e anota o release dos QMDs por sinal; a trás confere cada previsão e conta
  `mispredicted`. Linha `Front release notes (SL-4)`.
- **Difere da referência (decisão do codador):** sinal em espera não é valorado depois (perde a tabela até a retomada);
  QMD remendado por upload na fila não é lido; uma tabela por engine de compute; a soma segue a nossa regra de base, sem
  ler a palavra na memória.
- **Tabela `PublishedWords` com dois escritores** (`77f6a649`; lacuna 1 de 32.149): cada slot virou um seqlock; se a outra
  thread publica um valor diferente na mesma palavra, o slot fica inválido e a Frente drena, até quem escreveu por
  último publicar de novo. Custo no caminho padrão: uma troca atômica a mais por publicação, não medido.
- **Junção (planejador):** `acquire_equal` ficou no índice 40 e `front_release_notes` no 41 do registro; a tabela do
  `back-stats-harness` ganhou a linha nova. Na árvore junta: `policy-harness` e `back-stats-harness` (38 casos) passam;
  `frame-stats-harness` 506 casos em `o2` e `tsan`; `msvc-check` contra `dae6b1af`, ver `validation-log.md`.
- **Achado, preexistente:** `render_thread.cpp:1042` (`WaitForAllPosted`) falha 2 em 7 no build ASan, em código que a
  noite não tocou. **Resolvido em `ff388cae`:** era o teste (a Frente chegava à espera depois de o R já ter retirado o
  pacote); o canal não tem defeito. 0 falhas em 250 no ASan e no TSan (relato).
- **Na partida:** `acquire_answer=verify` com as políticas novas tem de dar zero erros, e `mispredicted` zero.

### 32.153 SL-5 (parte de compute) entregue por subagente e junto no `dev`; quadro da rodada (planejador, 2026-11-23; `2b068cec` a `f0417f70`; relato, não medido em jogo)

- **`gpu_written_lists=indirect`** (padrão segue `cut`; `critical-path-study.md` 8.6, SL-5). **Levada sem leitura de volta:**
  a entrada de 1 a 3 palavras que é toda a chamada de uma macro de compute (0xe74 no Ocarina); as palavras ficam num slot
  no host (`renderer_vulkan/vk_list_slots`), o dispatch sai indireto do slot e a palavra tomada por upload inline pousa
  no cache de buffers. **Cai no `cut`, contado por motivo:** a chamada de macro 3D de 2 palavras (0xe62, o draw) e todo o
  resto. Linha `Indirect lists (SL-5)`. `gpu_list_reads=verify` compara cada entrada levada com a leitura do `cut`.
- **Falta (decisão do codador de parar num ponto coerente):** o tipo draw. Enquanto ele não existe, um corte com entrada
  0xe62 ainda drena e espera a cópia: o ganho é parcial (hipótese).
- **Conferido pelo planejador na árvore junta:** `msvc-check` contra `dae6b1af`, 44 arquivos, 0 achados; `policy-harness`;
  `back-stats-harness`; `frame-stats-harness` 506 casos nos três builds. Relato do subagente: `gpu-written-lists-harness`
  89 casos e 22 de gancho; `command-list-harness`. **Não compilado na nuvem:** os arquivos Vulkan, `kepler_compute.cpp`,
  `buffer_cache.h`. `storage-cache-harness` já não compilava em `c9529fe3` (preexistente; vai ao `backlog.md`).
- **Rodada do Windows (uma política por vez sobre a anterior; Base e Combo; sem stats; 60 s na sacada):**
  controle; `front_wake=event,release_landing=fenced`; mais `acquire_equal=latched`; mais `front_release_notes=all`; mais
  `gpu_written_lists=indirect`. Uma partida com `acquire_answer=verify` e outra com `gpu_list_reads=verify`, com stats,
  para os contadores de erro (têm de dar zero). Derruba cada passo: imagem, canal preso (`[AcquireAlarm]`), ou sem ganho.

### 32.154 Leitura da primeira rodada SL: `fenced` trava e não ganha; `latched` não abre (planejador, 2026-11-23; `db835a32`, `docs/logs/2026-11-23-sl-db835a3/`)

- **Compilou no Windows** (primeira compilação completa de SL-1 a SL-5).
- **Medido, overlay, uma partida cada, sem stats:** Base `pin` 36,2 ms (controle). Base com `front_wake=event,
  release_landing=fenced`: 36,9 ms entre as quedas, com quedas a 8 a 11 FPS (máximo 183 ms, `1% low` 3,3 FPS); sem `pin`,
  uma partida não abriu. Com `acquire_equal=latched` somado: não abriu nenhuma vez.
- **Verificado nos logs.** (1) `fenced`, sem `pin`: três linhas `[ReleaseLanding]`, "a report ... which a suspended channel
  waits for, was dropped (a newer report won the address)"; o valor nunca pousa. É o descarte silencioso suspeitado em
  `critical-path-study.md` 8.5, agora visto. (2) Nos dois travamentos o `[AcquireAlarm]` mostra canal suspenso com a
  palavra **já no alvo** (canal 1, `>= 0x4d6` com 0x4d6; no `latched`, canais 5 e 1, `== 0x1` com 0x1), com o gerente de
  fences vazio. É a mesma assinatura do travamento do `posted` (32.146): a rechecagem não retoma um canal já atendido.
  (3) A partida chamada "full" rodou com `release_landing=at-once`: não mede o `fenced`.
- **Desvio da referência achado na leitura:** o SL-2 pôs atrás de fence também o release de QMD com soma; no `xLichx` esse
  pousa na execução (`front_qmd.h:591-592`, `FenceLanding()`), e só o release marcado como fence espera. São 31 acquires
  por quadro sobre soma.
- **Decisão:** não é ainda a medida justa do SL-2 (o modo perde releases e desvia da referência). Um delta de
  correção, e a medida seguinte decide: se, corrigido e com a imagem certa, ganhar menos de 2,5 ms, a alavanca cai
  (`critical-path-study.md` 8.7). SL-3 a SL-5 esperam.

### 32.155 Correção dos travamentos do `fenced` e do `latched`, por subagente, junta no `dev` (planejador, 2026-11-23; `2bec995f`, `a83f0e1c`, `43680d3d`; relato, não medido em jogo)

- **Causa do canal atendido que não retoma (verificada no código pelo codador; os alarmes batem):** uma retomada olha
  o canal duas vezes, o predicado de `Scheduler::ResumePending` e depois o passo em `Puller::ResumeNativeAcquire`. A
  primeira olhada gasta o que a tornou atendida (fecha a válvula ao drenar, ou toma o latch); a segunda decide de novo,
  acha "espere" e devolve falso. Todo turno repete o par. **Conserto:** `AcquireAnswer::ResumeMemo` guarda a resposta
  atendida até o passo, só com `release_landing=fenced` ou `acquire_equal=latched`. É a mesma assinatura do `posted`
  (32.146).
- **Report descartado:** em `QueryCacheBase::CounterReportAt` um report mais novo marcava o anterior como reescrito e o
  valor não pousava. Em `fenced`, report marcado sobre report marcado não reescreve: os dois pousam em ordem
  (`QueryPublication::Supersede`, `InOrderReports`) e cada um acende o latch. Seguem possíveis, com `[ReleaseLanding]`:
  invalidação e escritor fora de ordem.
- **Soma de QMD volta a pousar na execução**, como na referência (`front_qmd.h:591-592`). Atrás de fence ficam: release
  do puller com o bit de fence, release plano de QMD, report 3D com o bit, semáforo da cópia.
- **Conferido pelo planejador na junção:** `msvc-check` contra `78a9ad04`, 10 arquivos, 0 achados; `frame-stats-harness`
  `o2`, 508 casos. Relato: os três builds, `policy`, `back-stats`, `command-list`, `query-publication` (14 e 16 casos); os
  casos novos falham sem o conserto.
- **Deixas do codador:** (1) no padrão (`noted`), um "maior ou igual" atendido só por escritor que não publica (CPU do
  jogo) cairia no mesmo laço; nunca visto em jogo; o memo está desligado no padrão. (2) O release "máximo" de QMD
  (bit 19) aqui é tratado como plano; a referência faz `max(palavra, payload)` na execução.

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

