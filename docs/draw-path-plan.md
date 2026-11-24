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
| SP | pipeline sem parada global e Trás mais leve | SL, BAL e P-4 medidos sem ganho de quadro (32.156, 32.164, 32.166); BAL e P-4 `retirado`. **Aberto de novo: a divisão Trás/Render** (32.167), com comparação por função contra o Fritchii v6.2 e o teste `macro_on_back=off`. QR-1 (`qmd_read`) `entregue`, desligado | 32.156 a 32.167; `critical-path-study.md` 8 |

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

### 32.160 Desenho BAL: o que falta para o Combo render (planejador, 2026-11-23; rascunho; sobre `275aac08`)

Pedido do usuário: desenhar o equilíbrio E ~17 ms e R ~16 ms. Dois mapas de código por subagentes (o nosso e o do
`xFritchx` `c36d853`), com as linhas-chave conferidas pelo planejador. **O alvo de 32.159 muda com o que os mapas mostram.**

#### 1. O que os mapas mostram (verificado)

- **A divisão do draw já é a mesma da referência.** Lá o E faz `FlushCaching`, a busca do pipeline (padrão
  `FRITCHII_ONEF_E_PIPELINE=1`), os valores de handle e a metade de buffers; o R faz texturas, descritores, estado
  dinâmico e gravação (`one_follower.h:8-14`; `vk_one_follower_draw.cpp`, `FillAndPush`). Aqui é igual (`TryPostDraw`,
  `PlayDraw`).
- **Parte do "16,7 e 16,6" é contabilidade.** Lá o que não se posta é **emprestado**: o E dorme e o R executa a
  chamada. No modo rápido deles (`FRITCHII_ONEF_LEAN`) o dispatch de compute e o upload inline seguem emprestados
  (`OP_DISPATCH` e `COPY_E` são padrão 0). Aqui a mesma operação espera o R e roda no E (`CatchUpRender`). O tempo de
  parede é o mesmo; só muda em qual thread a CPU aparece. **Postar o compute (C2-5) não é o que a referência usa para
  chegar a 55 FPS.** Retirado de 32.159: "mudar de lado ~5 ms".
- **O E quase não espera o R:** 44 ms/s no total, 1,85 ms por quadro (`095246`, `E waited for R by site`: query 0,8;
  leitura de memória 0,55; corpo emprestado 0,25; o resto 0,25). Não é aí que o Combo perde.
- **A Frente espera o R em todo dreno, sem condição:** `GpuSplit::Drain`, `WaitUntil` e `WaitListCutSlow` chamam
  `RenderThread::WaitForRenderAtDrain` (`gpu_split.cpp:358`, `:385`, `:441`). Na referência, com `WAITS_E=1` (do modo
  rápido), os drenos que leem coisa do E (palavra de semáforo, listas, QMD, DMA de macro) esperam só a posição do E,
  mais o R até o último report que escreve na memória do jogo (`gpu_split.cpp:696-742`, `GuestWriteOpMark`).
- **Onde o Combo perdia antes das políticas SL (kernel, 8.1 do estudo):** o E dormia 11,55 ms por quadro esperando a
  Frente, presa em fence (5,6) e no driver (3,9; a cópia de lista, que no Combo passa por E, R e worker).

#### 2. Itens, cada um atrás de política desligada

| Item | O quê | Base | Teto |
| --- | --- | --- | --- |
| BAL-M | Uma partida do Combo com as cinco políticas e stats, e um perfil de CPU. Mais um contador: tempo da Frente esperando o R depois de o E já ter drenado, por sítio | não existe medida do Combo com as políticas SL | decide a ordem do resto |
| BAL-1 | Dreno da Frente sem esperar o R: `Drain`, `WaitUntil` e `WaitListCutSlow` esperam só o E; a entrada do rasterizador que precisar do R o alcança na hora (`CatchUpRender` na Frente já faz isso), e a marca do último report postado cobre a leitura de palavra. Rota `e` dos sítios de dreno na tabela do BAL-0 | referência, `WAITS_E=1`; a espera incondicional daqui | não medido; 32.136 estimava 2,8 a 3,3 ms |
| BAL-2 | Draw levado pelo slot (`DrawCarried`, SL-5) postado ao R em vez de emprestado | hoje todo draw levado estaciona o E com `render_thread=on` (32.158) | não medido |
| BAL-3 | As listas no Combo: conferir no log da BAL-M se `indirect` zerou a espera da cópia | 3,9 ms por quadro no kernel antes do SL-5 | até 3,9 ms |

- **Não entram:** postar o dispatch (C2-5) e o upload inline, pelo que está em 1; mover a metade de buffers para o R.
- **Risco do BAL-1:** depois de um dreno a Frente usa o rasterizador supondo o R em dia (`EnterFrontDrain`,
  `CheckThirdThread`). Em `lazy` esse estado só vale depois de a Frente alcançar o R de fato; cada entrada que hoje
  confia no dreno precisa do alcance explícito. Contador de dono (`owner_third`) tem de ficar em zero.
- **Derruba:** imagem diferente de `render_thread=off`; `owner checks` diferente de zero; Combo com tudo ligado acima da
  Base com tudo ligado depois de BAL-1 e BAL-2.

#### 3. Caminho mínimo em série e peças móveis (usuário, 2026-11-23: "um desenho que fique fácil de movimentar as partes")

- **O caminho mínimo é de mão única:** jogo → Frente (decodifica) → E (registradores, memória do jogo, buffers) → R
  (texturas, descritores, gravação) → worker (submit) → GPU → thread de fences → memória do jogo. Em mão única o quadro
  tende ao estágio mais longo.
- **A única volta que o jogo exige** é a última: o valor que só existe depois de a GPU terminar (report marcado como
  fence, download) pousa na memória e o jogo, ou o canal suspenso nele, segue. Isso custa a latência do tubo algumas
  vezes por quadro e não se tira.
- **Toda outra volta é serialização nossa**, e é a lista do que falta tirar: Frente esperando o E (dreno de acquire,
  lista, leitura de macro), Frente esperando o R (todo dreno, hoje), E esperando o R (`CatchUpRender`, 1,85 ms), E ou
  Frente esperando a GPU (`Finish`, fence forçado, cópia de lista).
- **BAL-0, tabela de rotas** (a peça que torna as outras móveis). Um lugar só (`video_core/render_route.h`) declara,
  por tipo de operação fora de draw e por sítio de dreno da Frente: o que lê e escreve (do E: cache de buffers, memória
  do jogo, motores; do R: caches de textura e de query, scheduler, fences) e a **rota**: `e` (roda no E depois de
  alcançar o R, o de hoje), `lend` (o R roda, o E dorme), `post` (o R roda, o E segue); para dreno: `e+r` (hoje) ou `e`.
  A política `render_route=<operação>:<rota>,...` escolhe; rota não implementada para uma operação é recusada com erro
  na linha `[Policy]`. Uma linha de stats por operação e por sítio: quantas, e o tempo esperado. Mover uma peça passa a
  ser trocar uma palavra e medir; BAL-1 e BAL-2 viram entradas da tabela, e a BAL-M sai da mesma linha.

#### 4. O que não sei

Sem a BAL-M não sei onde estão hoje os ~37 ms do Combo com as políticas ligadas. A leitura de que são as listas e a
espera da Frente pelo R é hipótese, apoiada no kernel de antes das políticas e no que aconteceu na Base (32.157).

### 32.161 BAL-0, BAL-1 e BAL-2 entregues por subagente e juntos no `dev` (planejador, 2026-11-23; `641f7213`, `eeb30718`, `0cb18723`, merge `d05ef686`; relato, não medido em jogo)

Experimentos de 4.1: desligados por padrão, sem revisão prévia. Estado: `entregue`, sem build do Windows e sem partida.

- **Desvio do desenho (aceito):** o registro de políticas só tem modos fixos, então é uma política por linha móvel,
  `route_<linha>`, e não `render_route=...`; a rota `e+r` é o modo `e-r`. São 12: onze drenos (`e-r`/`e`) e
  `route_carried_draw` (`lend`/`post`). A tabela é `kTable` de `video_core/render_route.h`; mover uma parte é trocar
  a rota da linha. Só agem com `render_thread=on`; o log diz `[RenderRoute] routes: ...`, ou avisa que estão inativas.
- **Drenos que ficam em `e-r`** (a tabela nem lista `e`): `bind` (escreve estado que o R lê), `front_3d` (não
  auditado), `front_compute` (uma vez por estado), `other`, `back_macro_verify`. As operações do E (`op_*`) estão na
  tabela só com a rota de hoje: `lend` e `post` listados e recusados.
- **BAL-1:** com a rota `e`, `GpuSplit::Drain`, `WaitUntil` e `WaitListCutSlow` não esperam o R; a Frente entra num
  intervalo "E drenado" (`RenderThread::EnterFrontEDrain`) e a primeira entrada do rasterizador que toca estado do R
  o alcança em `RasterizerVulkan::CatchUpRender` e promove o intervalo. Só `MustFlushRegion` com a parte do cache de
  buffers deixou de alcançar. Relato do codador: fences, listas, slots e leituras de macro continuam alcançando, então o
  ganho de `list_cut` e `gpu_written_list` deve ser pequeno; a marca `GuestWriteOpMark` da referência não foi portada,
  porque report postado só escreve na memória do jogo por uma entrada de fence, que alcança o R.
- **BAL-2:** `RasterizerVulkan::DrawCarried` posta pelo `TryPostDraw` com o slot; o R grava `vkCmdDrawIndirect`. O
  que o `TryPostDraw` recusa é emprestado como antes. A cópia para o slot ficou no E.
- **Conferido por mim no diff:** com tudo desligado, os três sítios de dreno chamam `WaitForRenderAtDrain` e
  `EnterFrontDrain` como antes, `CatchUpRender` e `MustFlushRegion` não mudam de caminho, e `DrawCarried` empresta.
- **Linha nova** `Routes (BAL)`, depois de `Render thread`: drenos por sítio com a rota e a espera pelo R, a espera
  adiada ("later"), as esperas do E pelo R por operação, e postados e emprestados do draw levado.
- **Resíduos declarados (hipótese, sem caso):** com `release_landing=fenced`, um acquire de rota `e` pode ler a
  palavra velha uma vez e consultar de novo; sem streamer de samples, a escrita imediata no R não está coberta.
- **Falta:** postar a cópia do slot ao R (hoje o E espera o R em cada entrada levada) e a BAL-M. Perfis prontos em
  `tools/windows/vibeden.profiles.psd1`: `combo-sl` (controle) e `combo-bal`.
- **O que derrubaria:** `Routes (BAL)` com a espera "later" igual à que saiu do dreno (a espera só mudou de lugar
  pela terceira vez), ou quadro igual entre `combo-sl` e `combo-bal`.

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

### 32.163 P-4, escritas de macro em bloco, entregue por subagente e junto no `dev` (planejador, 2026-11-23; `33354e4f`, `bf005548`, `c3dcf6a0`, merge `082b3e83`; relato, não medido em jogo)

Experimento de 4.1: política `macro_write_batch=off|on|verify`, **`off` por padrão**. Estado: `entregue`, sem build do
Windows e sem partida. Pré-desenho: `ocarina-walk-design.md` 5.

- **Forma:** só entra a escrita de macro 3D que a Frente já marca quieta (`ring_shortcuts=on`, método fora da máscara de
  execução). Sozinha, sai como a entrada de hoje; se a seguinte chega com ela ainda aberta e não publicada, a entrada
  vira no lugar um `Kind::MacroBlock` e as próximas entram no fim (`MacroWriteBatch::Append`, `video_core/macro_write_batch.h`).
  Fecha em qualquer outra entrada, na publicação, em 256 pares, no fim do anel ou na falta de espaço.
- **Na trás:** `GpuSplit::ExecuteMacroBlock` consome o sink uma vez e `Maxwell3D::ApplyQuietMacroWriteBlock` aplica par a
  par, em ordem, refazendo a checagem de rota; o par recusado vai por `CallMethod` e é contado. O `view_epoch` sobe por par.
- **A referência faz parecido** (`PairWrite` e `pairs_header` no `xFritchx`, relato do codador): lá o bloco adia a
  publicação; aqui não, para não mexer em `front_publish`, então a publicação a cada 8 palavras corta blocos.
- **Conferido por mim no diff:** com `off`, `Maxwell3D::FrontWrite` chama `GpuSplit::MacroWrite` como antes, atrás de um
  teste de `bool`; o `case` novo de `GpuSplit::Execute` não é atingido.
- **`verify`:** aplica cada par como entrada própria e confere rota, registrador, sombra e flags de sujo; conta e loga as
  16 primeiras diferenças. Não serve para medir.
- **Linha nova** `Macro write batch (P-4)`: blocos/s, escritas por bloco, quietas sozinhas, pares que a trás recusou.
- **Estimativa do codador (hipótese):** ~26 mil escritas por quadro em ~9 mil blocos (base: partida `084040`, 2,16
  escritas por corrida), ~17 mil despachos a menos; ganho no E de **0,2 a 0,7 ms**, abaixo do 1,0 a 1,5 de 32.162, porque o
  trabalho de `ApplyQuietMacroWrite` continua e só o despacho por entrada sai.
- **O que derrubaria:** `escritas por bloco` perto de 2 com o quadro igual; ou diferença no `verify`.

### 32.164 Leitura da rodada BAL e P-4: sem ganho, os dois caem (planejador, 2026-11-23; `95637bee`, `docs/logs/2026-11-23-bal-95637be/`; uma partida por braço)

O build compilou de primeira (BAL, P-4, overlay por thread, estatísticas por nível). Imagem certa nas três partidas.

| Braço (Combo com as políticas SL, sem stats, overlay) | Quadro | Frente | Trás | Render |
| --- | --- | --- | --- | --- |
| `combo-sl`, build `64b0137f` (controle; outro build, mesmo dia) | 38,9 ms | 15,2 (+7,9 de giro) | 24,3 (+3,5) | 10,2 (+10,7) |
| `combo-bal`, `184217` | 42,2 ms | 17,9 (+8,6) | 28,4 (+3,9) | 11,4 (+12,4) |
| `combo-bal p4`, `184411` | 43,9 ms | 19,4 (+9,3) | 30,1 (+4,4) | 13,1 (+12,5) |

- **BAL-1 fez o que devia e o quadro piorou ~3 ms** (ruído de uma partida ~1,5). Em `184549`, a linha `Routes (BAL)`
  mostra os drenos de rota `e` com espera pelo R de 0,0 ms/s e a espera adiada em 0,2 ms/s: a espera da Frente pelo R no
  dreno não era o custo. **Retirada** da premissa de 32.160 ("a Frente espera o R em todo dreno" como perda do Combo).
- **BAL-2 não agiu:** `carried_draw post: posted 0/s, lent 0/s`. Na sacada não há draw levado pelo slot; o tipo draw do
  SL-5 (32.158) também não tem o que fazer nessa cena.
- **P-4 funciona e não rende:** 338 mil blocos/s, 2,74 escritas por bloco, 928 mil escritas em bloco/s, 0 recusadas pela
  trás; o quadro e o trabalho da trás não baixaram (30,1 contra 28,4 ms, na mesma proporção do quadro).
- **O que a rodada mostra de novo (medido, `184549`, com stats médio):** a trás trabalha 73% da janela e gira mais 10%;
  a Frente espera a trás em 761 a 775 drenos/s, 290 ms/s; o E alcança o R 2.727 vezes/s, com `op_memory_flush` 65 a 68
  ms/s e `op_query` 31 a 32 ms/s. **No Combo o trabalho da trás (24 a 28 ms sem stats) é o mesmo da Base (23,8 ms,
  32.162): a thread de render não tirou trabalho da trás, só acrescentou o dela.**
- **Decisão (`AGENTS.md` 4.1):** BAL-0, BAL-1, BAL-2 e P-4 `retirado`; o código saiu (`7237cf5f`, `e07dd911`, merge `74a91e9d`). Ficam o
  overlay por thread e as estatísticas por nível, que funcionaram.
- **O que derrubaria esta leitura:** o controle `combo-sl` repetido no build `95637bee` dar ~42 ms (a diferença seria
  do build ou do dia, não do BAL).

### 32.165 Retirada da leitura de 32.164 sobre o BAL: o controle e os braços eram de tipos de build diferentes (planejador, 2026-11-23)

- **Verificado nos `.info`:** o controle `combo-sl` (`64b0137f`) é `BuildType: Release`; as três partidas de `95637bee`
  são `BuildType: RelWithDebInfo` (a configuração local do usuário mudou entre os dois builds). O projeto só põe as
  opções de otimização do MSVC no `Release`; `RelWithDebInfo` fica com `/Ob1` e é mais lento (`vibeden.ps1` avisa no
  configure). Eu não conferi o `.info` antes de comparar (`AGENTS.md` 7: os dois braços na mesma configuração).
- **Cai:** "o BAL piorou o quadro ~3 ms" e "no Combo a trás trabalha 24 a 28 ms" (o 28 é do build lento; o 24,3 do
  `Release` fica). **O código do BAL voltou ao `dev`** (reversão da retirada `e07dd911`).
- **Fica:** o P-4 sem ganho (42,2 contra 43,9 ms, os dois no mesmo build, uma partida cada) e fora do `dev`; a BAL-2
  sem ação na sacada (0 draws levados por segundo); a espera pelo R no dreno em 0,0 ms/s com a rota `e`.
- **Falta, para decidir o BAL:** `combo-sl` e `combo-bal` no mesmo build `Release` (`windows-pending.md`).

### 32.166 O par do BAL no mesmo build: empate, o BAL cai (planejador, 2026-11-23; `eda23223`; duas capturas do overlay, sem `.info`)

| Braço (mesmo build, sem stats) | Quadro (média) | Frente | Trás | Render | >40 ms | 1% low |
| --- | --- | --- | --- | --- | --- | --- |
| `combo-sl` | 37,6 ms | 15,3 (+8,0 de giro) | 25,1 (+3,8) | 10,9 (+10,6) | 472/min | 21,2 FPS |
| `combo-bal` | 37,7 ms | 14,7 (+7,7) | 23,5 (+3,4) | 9,6 (+10,2) | 293/min | 22,1 FPS |

- **Sem ganho de quadro** (0,1 ms, dentro do ruído). O trabalho por thread cai ~1 ms em cada uma e a cauda parece um
  pouco melhor, com uma partida por braço: não basta para manter 1.100 linhas. **BAL `retirado`; o código saiu de novo.**
- O tipo de build das duas não foi conferido (vieram só as capturas); as duas são do mesmo executável, o que basta para o par.
- Fica do BAL o que ele mediu: a espera da Frente pelo R no dreno não é custo do Combo.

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

