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
| SP | pipeline sem parada global e Trás mais leve | Rodada lida (32.145, 32.146): XP-1 `posted` `retirado` (trava) e XP-2 `direct` `retirado` (+15 ms e imagem errada); XP-3 camada 2 fica atrás de `render_thread=on` (−1,3 a −2,5 ms, imagem certa). Próximo: XP-4, contadores de teto de reaproveitamento (`em implementação`). SP-T `retirado` (32.131) | 32.116 a 32.146 |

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

### 32.132 Parecer do diff SP-T-M `1a1982ed` (revisor, 2026-11-22; sobre `56213a20`)

**Veredito:** bloqueado como diagnóstico mantido. [B] abertos: SP-T-M-B1 e SP-T-M-B2.

- **[B] SP-T-M-B1 — Uma espera pode ser repartida entre dois relatórios.** A Frente fecha a amostra em
  `Tracker::OnWordRead`, somando em atômicos separados o número de esperas, tempos e balde de p95.
  Em paralelo, E pode chamar `Tracker::Take`, que zera cada campo isoladamente
  (`forced_wait_slice.h:102–134`, `back_thread_stats.cpp:1108–1124`, `vk_rasterizer.cpp:1741–1743`).
  A sonda com uma pausa após o incremento do contador deu uma janela com 1 espera e zero ticks, seguida
  de outra com 0 esperas, 100 ticks de espera, 20 de intervalo e p95 positivo. As médias podem sair zeradas
  mesmo com tempo acumulado. **Fecha quando** uma espera contada entra inteira em uma janela, incluindo o
  balde, ou o relatório explicita descarte e o conta. Testar um fechamento concorrente com a troca de
  janela. Eu publicaria cada espera fechada como um registro unido, com buffer limitado e descarte contado
  se lotar, ou usaria a mesma exclusão no fechamento e na coleta com a sonda ligada.

- **[B] SP-T-M-B2 — A próxima leitura de semáforo pode passar sem fechar a amostra.**
  `BufferMethods::SemaphoreAcquire` chama `ProcessSemaphoreAcquire`, que lê a palavra antes do
  laço e a relê nele sem `NoteWordRead` (`puller.cpp:694–703,760–763`). A linha promete a primeira leitura
  de qualquer canal. Se a rota direta vier entre uma espera forçada e o próximo trigger inscrito,
  o intervalo pode incluir o laço bloqueado inteiro. **Fecha quando** a primeira leitura direta
  também encerra a amostra, ou a população é delimitada na especificação e na linha. Cobrir a
  sequência espera forçada → acquire direto → leitura instrumentada.

- **[D] SP-T-M-D1 — A janela observada serve à triagem.** Em cinco linhas de `181128`, entre 55 e
  75 s, a espera ficou em 134–142 ms/s e a fatia em 1,32–1,36 ms/s. `back_consumed_ticks` soma
  o tempo integral de entradas concluídas, que pode incluir espera dentro de `Execute`
  (`gpu_split.cpp:698–708`). A linha não identifica o sítio que fechou o intervalo. Os números sustentam
  investigar a espera de fence do Gargalo 1 de `critical-path-study.md` §4. A retirada do tíquete
  em 32.131 continua sustentada pela guarda de fim de lista e pela falta de draws e dispatches antes
  do marcador. A fatia da rodada, isoladamente, não prova o ganho nem identifica qual poll a encerrou.

**Rodou:** leitura do diff, conferência de cinco janelas do log e sonda C++ de retenção entre atualizações.
**Não rodou:** harness, mutantes, MSVC ou nova partida, já registrados no relato e na validação.

### 32.133 Relato: NAF-M entregue, a linha `Forced fence wait tail` (codador, 2026-11-22; verificado no código e no harness, não medido em jogo)

- **O que mede (grupo `split`, nível `medium`).** Por espera forçada (`FenceManager::WaitPendingFences(true)`, o marcador
  `SignalFence(func, true)`): o tempo total da Frente; a emissão (até o marcador estar na fila: o fence coalescido e o
  `FlushCommands`); os fences à frente do marcador (da fila até o fim do fence anterior na thread de fences); a cauda (do
  fim do anterior, ou da fila se ele terminou antes, até a operação do marcador): a parte que existe só porque o
  marcador fecha um lote novo no fim da fila; e o despertar da Frente. Mais: marcador real ou stub, fração das esperas
  sem nada à frente, média e p95 da cauda. Por segundo em ms/s; **por quadro = ms/s ÷ FPS**. Regra do 32.131: cauda de
  1,5 ms por quadro ou mais na Base abre o desenho pequeno; abaixo, a espera só cai com 1A.
- **Lacunas decididas.** (1) A "conclusão do marcador" é a execução da operação dele na thread de fences, depois do
  `PopAsyncFlushes` e das operações do mesmo fence, não o retorno do `WaitFence`: inclui o que entrega a Frente.
  (2) "Fim do fence anterior" é o fim do ciclo completo dele na thread (depois das operações), a mesma base. (3) Só o
  caminho com thread de fences (Vulkan); sem ela o estado fica zero. (4) Primeira janela da sessão: relógio ainda não
  calibrado, cauda no balde 0.
- **Interferência (`measurement.md` 2).** Ligado: três relógios por espera forçada e um por fence que a thread termina.
  Desligado: um carregamento relaxado por espera forçada e por fence terminado; sem relógio nem trava nova.


### 32.134 Decisão do parecer 32.132: a SP-T-M sai do código (planejador, 2026-11-22; sobre `79bdbb09`)

SP-T-M-B1 e SP-T-M-B2 procedem. Em vez de consertar, a medida sai: o SP-T que ela servia foi retirado (32.131) e a
`Forced fence wait tail` (NAF-M, 32.133) já conta a espera forçada por partes. Pedido ao codador: remover
`forced_wait_slice.h`, a linha `Forced fence wait slice`, as chamadas e os casos e mutantes dela, sem tocar a NAF-M.
SP-T-M-D1 fica registrada: a fatia de `181128` valeu como triagem.

### 32.135 Parecer do diff NAF-M sobre `2e7f322a` (revisor, 2026-11-22; sobre `604db688`)

**Veredito:** bloqueado como medida da espera de acquire. [B] abertos: NAF-M-B1 a B3.

- **[B] NAF-M-B1 — Os campos da mesma espera voltaram a se dividir entre janelas.**
  `TailTotals::Note` soma cada campo separadamente e `Take` zera cada um em paralelo com a
  Frente (`forced_wait_slice.h:178–216`, `back_thread_stats.cpp:1135–1148`; mesma causa da 32.132).
  Com a coleta após o incremento de esperas, a sonda deixou 1 espera sem tempo na primeira
  janela e 1 stub com 0 esperas na segunda. `naf.waits - naf.stubs` então dá
  `UINT64_MAX` antes da conversão para taxa. **Fecha quando** tipo, tempos e balde de uma espera
  pertencem à mesma janela, com um teste de troca concorrente. Eu faria o fechamento e a coleta
  trocarem o agregado inteiro sob a mesma exclusão, só com a sonda ligada, e fora do mutex da
  entrega. Um buffer limitado de registros completos com descarte contado também serve.

- **[B] NAF-M-B2 — A emissão e o despertar podem contar o mesmo tempo.** A thread de fences já
  pode executar o callback assim que `SignalFence` solta `guard`, antes de o produtor voltar de
  `InvalidateGPUCache`. `queued` só é carimbado depois desse retorno
  (`fence_manager.h:171–191,225–246`). Com início 100, conclusão anterior 120, callback 150,
  retorno 180 e fim 200, a sonda deu total 100, emissão 80 e despertar 50. A soma dá 130.
  Uma conclusão anterior que ocorre entre a publicação e o retorno ainda pode aparecer como
  “nothing ahead”. Além disso, `start` vem depois do primeiro `SignalFence` coalescido
  (`fence_manager.h:200–220`), embora o relato inclua esse fence na emissão. **Fecha quando**
  a publicação do marcador é carimbada na transição que o torna consumível e as parcelas
  fecham o total mesmo com callback antecipado. Começar antes da emissão coalescida ou
  explicitar e medir esse trecho em separado. Cobrir marcador antecipado, fila com trabalho
  e emissão coalescida.

- **[B] NAF-M-B3 — A linha soma outros caminhos de espera à espera que se quer reduzir.** A sonda
  liga em todo `WaitPendingFences(true)`. O argumento padrão de `ReleaseFences` é `true`
  (`rasterizer_interface.h:128`). `ProcessFenceActionMethod` pode aguardar em E e
  `RequestGuestHostSync` também passa pelo gerente (`puller.cpp:370–375`,
  `query_cache.h:700–703`). A linha junta tudo como se fosse espera da Frente por acquire.
  **Fecha quando** a origem é identificada e o limiar de 1,5 ms/quadro usa apenas a população
  da hipótese. Instrumentar a origem em `ForceFencesForAcquire` e testar duas origens na mesma
  janela é uma opção.

- **[D] NAF-M-D1 — Cauda observada ainda precisa ser explicada pelo lote novo.** Até o stub passa
  por `PopAsyncFlushes` e pelo laço de callbacks (`fence_manager.h:365–381`). Só o fence real
  tem `scheduler.Flush` e espera pelo tick (`vk_fence_manager.cpp:23–45`). A contagem de stubs
  sem a separação dos tempos não diz quem compõe a cauda. Para julgar o Gargalo 1 de
  `critical-path-study.md` §4, comparar a cauda real e stub e os dados efetivamente entregues.
  Se o tempo vier de trabalho de entrega necessário ou de acordar a thread, esperar só o que
  já estava comitado não tem o ganho que a cauda bruta sugere.

**Rodou:** leitura do diff, produtores, consumidores e sonda C++ de publicação antecipada e troca
de janela. **Não rodou:** baterias já relatadas ou a partida Windows com NAF-M.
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

### 32.137 Decisão do parecer 32.135 (NAF-M) e delta ao codador (planejador, 2026-11-22; sobre `ddc85593`)

Os três bloqueios procedem. Delta **NAF-M-D1**, no lote de diagnósticos (`inbox/coder.md`):

- **NAF-M-B1:** fechamento e coleta trocam o agregado inteiro sob a mesma exclusão, só com a sonda ligada e fora do
  mutex da entrega; tipo, tempos e balde de uma espera ficam na mesma janela. Teste de troca concorrente.
- **NAF-M-B2:** o marcador é carimbado na transição que o torna consumível, e as parcelas fecham o total mesmo com o
  callback antecipado; a emissão coalescida é medida à parte, com o início antes dela. Casos: marcador antecipado,
  fila com trabalho, emissão coalescida.
- **NAF-M-B3:** a origem é marcada em `ForceFencesForAcquire`; a linha separa a espera do acquire das outras
  (`ProcessFenceActionMethod`, `RequestGuestHostSync`), e o limiar de 1,5 ms por quadro vale só para a do acquire.
- **NAF-M-D1 (do revisor):** incorporada: a cauda sai separada para marcador real e stub, com os bytes entregues em
  cada uma. Se a cauda for trabalho de entrega necessário ou só o acordar da thread, o desenho pequeno não abre.

### 32.138 Relato: retirada da SP-T-M e VM-0-D5 entregues (codador, 2026-11-22; verificado no código e no harness, não medido em jogo)

- **Retirada.** Saíram `Tracker`, `Totals` e `SliceTicks` de `forced_wait_slice.h`, a linha `Forced fence wait slice`, o contador
  `back_consumed_ticks` (e a escrita dele em `BackLoop`), as chamadas do `puller.cpp`, os casos e os mutantes `fws-*` da
  fatia. **Decisão local:** o arquivo e o namespace `ForcedWaitSlice` ficam, porque a NAF-M usa a `Tail`, o `TailTotals`, os
  baldes e o percentil que estão neles; trocar o nome tocaria a NAF-M (o pedido proíbe). O nome é herdado da SP-T-M e um
  renome é um commit à parte, se o planejador quiser.
- **VM-0-D5.** O numerador da fração explicada fica limitado a zero: censo em queda sob total em alta imprime 0% e as duas
  variações com sinal continuam ao lado.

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

### 32.140 Lote XP: as paradas e a camada 2 viram experimentos (planejador, 2026-11-22; sobre `5c61ed2f`)

Regra nova (`AGENTS.md` 4.1): desempenho começa por experimento desligado por padrão, sem desenho nem revisão prévia.

- **1A e 1B saem de `parado`.** O desenho de 32.116 recusou o mecanismo da referência (leitura direta da palavra,
  release de fence postado) e pôs um próprio no lugar; foi o próprio que SP-B1 a SP-B4 bloquearam. Os dois voltam na
  forma da referência, como XP-1 e XP-2. SP-B1 a SP-B4 passam a valer na promoção, com a medida na mão.
- **A camada 2 (32.136) vai ao codador sem esperar o parecer:** já age só com `render_thread=on`, que é opt-in.
- **A partida da linha D5 e o NAF-M-D1 (32.137) saem da fila:** o XP-1 responde mais barato o que eles iam medir.

| | O que faz, como a referência | Política (padrão desligado) | Grandeza e previsão (hipótese) | Derruba |
| --- | --- | --- | --- | --- |
| XP-1 | O acquire não atendido deixa de parar F e E: a Frente posta `ReleaseFences()` no anel e suspende o canal (`xFritchx` `c36d853`, `engines/puller.cpp`, `ReleaseFencesForReadable`, ramo `no_wait`). Para a imagem, o release que o jogo espera só pousa depois do fence que leva os downloads comitados antes dele (`xLichx` `1d471c6`, `query_cache/query_cache.h:399-402`, `fence_manager.h:88-97`), ou na hora quando não há download de buffer pendente (`xFritchx`, `RasterizerVulkan::OneFollowerFenceClean`). O codador escolhe a que couber no nosso gerente de fences | `native_acquire_fences=posted` | fome do E: −3,5 ms na Base e −5 ms no Combo, o que `idle` já mediu com a imagem quebrada (32.116) | brilho ou folhagem mudam (roteiro de `speed-round.md` V1.5); menos de 1,5 ms na Base |
| XP-2 | O acquire que a Frente não prova suspende o canal sem dreno. A Frente lê a palavra direto da memória do jogo, sem trava (valor velho só atrasa a retomada em uma volta), com latch aceso na escrita da trás e válvula de 1 ms (`xFritchx`, `engines/puller.cpp` 2540 a 2600; `nx2.h`, `Nx2SemaphoreWaiters::OnWrite`; `gpu_thread.cpp:92`) | `acquire_answer=direct` | fome do E: −1 a −2 ms na Base; no Combo cada dreno evitado também deixa de esperar o R (~3 ms) | canal preso; imagem errada |
| XP-3 | C2-1 a C2-5 de 32.136, na ordem de lá, um commit cada | `render_thread=on` (já opt-in) | maior estágio: E do Combo de ~22 para ~17 ms | o E do Combo não cai 3 ms |

- **Medida.** As peças só rendem juntas (Etapa 0: no Combo, tirar só as listas piorou), então medem-se juntas primeiro
  e separadas depois: 60 s parado na sacada, sem stats, Base e Combo de hoje (36,1 e 39,5 ms) contra os mesmos com as
  políticas novas. Previsto para o conjunto: Combo em 27 a 31 ms (32 a 37 FPS).
- **O que fica para depois deste lote:** as listas sem leitura de volta (1C de 32.116, cerca de 2 ms) e o que a fome
  do E ainda mostrar. O piso é a Frente, 18,6 ms (32.119 §1).
- **Promoção** de cada política: com ganho e imagem certa, desenho curto do que ficou, testes, revisão do diff e A/B.
  Sem ganho, o código sai no commit seguinte e a linha vai a `plan.md` 5.

### 32.141 Relato: XP-1 e XP-2 entregues, experimentos desligados (codador, 2026-11-22; verificado no código e nos harnesses, não medido em jogo)

- **XP-1 (`native_acquire_fences=posted`).** No acquire não atendido, depois do dreno, a Frente não faz a espera forçada:
  posta à trás `OnGpuThreadIdle` (cria o fence da coalescência e submete) e `ReleaseFences(false)` e o canal suspende
  (`PostFenceRelease`, `puller.cpp`); no turno ocioso da suspensão posta uma vez de novo, no lugar da espera forçada de
  `idle`. No gerente de fences, `SignalFenceCoalesced` roda o release na hora só sem download pendente (`ShouldWait()` e
  `ShouldFlush()` falsos); com download pendente, ele entra nas operações não comitadas e pousa depois do
  `PopAsyncFlushes` do fence que o leva. Linha `Posted fence releases (XP-1)`. Referência: `xFritchx` `c36d853`
  (`ReleaseFencesForReadable`, sem espera) e `xLichx` `1d471c6` (`fence_manager.h`, report com fence pousa depois dele).
- **XP-2 (`acquire_answer=direct`).** Como `noted`; o que a Frente não prova ela lê direto da memória do jogo
  (`ReadWordDirect`: carga atômica relaxada, sem trava, sem dreno). Atendido: segue. Não atendido: registra um waiter em
  `AcquireAnswer::DirectWaiters` e suspende sem dreno, postando a liberação de fences como o XP-1. A escrita que pousa
  (`PublishLanded`, `PublishLandedReport`, na trás ou na thread de fences) acende o latch. Poll: latch, palavra, e só com
  a válvula de 1 ms aberta o caminho drenado de hoje. Linha `Direct acquires (XP-2)`. Referência: `xFritchx` `c36d853`
  (`Nx2SemaphoreWaiters`, `SemaphoreReadableNow`, poll de `CanResumeAcquire`).
- **Separação.** Saem separados, mas o XP-2 sozinho posta a liberação sem a ordem de pouso do XP-1: a imagem do XP-2 se
  confere com `native_acquire_fences=posted` junto (sem ele, o pouso dos downloads fica como em `idle`).
- **Lacunas decididas (viram o desenho da promoção).**
  1. Thread: `ReadWordDirect` lê na Frente, sem trava, a palavra que a trás, a thread de fences ou a CPU do jogo podem
     estar escrevendo; carga atômica relaxada de 4 bytes alinhados. Página marcada como escrita pela GPU cai no dreno.
  2. Dono: `DirectWaiters` é global da sessão, chave = o `Puller` suspenso, até 64 waiters, sob um mutex (escrita na trás e
     na thread de fences, registro e consulta na Frente); cheio, o acquire volta ao caminho drenado. Limpo a cada partida
     do split (`GpuSplit::Start`). Não há remoção na destruição do `Puller`: um canal destruído suspenso deixa a entrada até
     o próximo `Start` (o endereço é só chave).
  3. Lifetime: o release adiado do XP-1 roda na thread de fences, fora do `PublishScope`: não é publicado para o `noted`
     (`MetByPublished` não o vê); o latch do XP-2 vê.
  4. `ReleasesLandAtOnce` continua verdadeiro em `posted`: um `MetByQueued` pode passar um acquire cujo release ainda vai
     pousar depois; a ordem dos comandos na trás vale, só a CPU do jogo vê depois.
  5. Custo do teste de download pendente: dois pares de travas (buffer e texturas) por release coalescido, só em `posted`.
  6. `regs.acquire_*` não são escritos quando o XP-2 passa o acquire pela palavra lida, como no caminho `noted`.
- **Harnesses:** o stub do `query-publication-harness` não tinha os ganchos da NAF-M (a entrega 32.133 não rodou esse
  harness; corrigido em commit próprio). Os fakes do `command-list-harness` ganharam `OnGpuThreadIdle` e `GetPointer`.
- **Não feito:** o item de tempo dos harnesses (pedido à parte em `inbox/coder.md`) e o XP-3 (próxima entrega).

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

### 32.143 Leitura: Base com XP-1 e XP-2 travou aos 26 s (planejador, 2026-11-22; `3dd39272`, `docs/logs/2026-11-22-xp-3dd3927/`)

- **Verificado no log (uma partida, sem stats).** `[Policy]` confirma `native_acquire_fences=posted` e
  `acquire_answer=direct`, `render_thread=off`. A imagem 512 sai aos 23,2 s; a sessão fecha com 707 imagens; a última
  linha do jogo é de 25,98 s e a seguinte é o `ForceStop` aos 104,1 s. 8.192 retomadas de canal até 24,6 s, sem erro
  nem alarme. O jogo parou logo depois do vídeo de abertura, em silêncio.
- **Hipótese (não confirmada).** Com `posted`, o release com download pendente fica em `uncommitted_operations` à
  espera de um fence; a Frente pede esse fence uma vez por suspensão (32.141). Se o fence não nasce, o release não
  pousa, o latch de `direct` não acende e o canal fica suspenso para sempre.
- **Falta saber qual dos dois trava:** uma partida só com `posted` e uma só com `direct`.
- **Regra violada pelo experimento:** nada falha em silêncio (`AGENTS.md` 5.1). Canal suspenso por mais de 2 s tem de
  virar erro no log, com o canal, a palavra e o que está pendente, em qualquer nível de stats.
- **C2-5 (32.142):** `parado`; a razão do codador vale (pede retrato do estado do compute e ordem do cache de buffers).
  Retoma se, depois da medida do XP-3, o dispatch for o maior resto do E.

### 32.144 Relato: o travamento do XP-1 e o alarme de 2 s (codador, 2026-11-22; causa verificada no código, não medida em jogo)

- **Causa (verificado no código).** Com `native_acquire_fences=posted`, o release de um report final na criação
  (`is_synced`, `QueryCacheBase::CounterReportAt`) ia a `FenceManager::SignalFenceCoalesced`, que o adiava para depois de um
  fence quando havia download pendente (32.141). Logo depois da chamada o produtor faz `streamer->Free(new_query_id)`: a
  operação adiada lia `query_base->value` de um slot liberado, que outro report reaproveita. A palavra recebia outro
  valor, o latch do `direct` não acendia e o canal ficava suspenso para sempre. Era um defeito do XP-1, com ou sem XP-2.
- **Correção.** O query cache pergunta antes (`RasterizerInterface::PostedReleaseMustWait`) e, com download pendente, toma
  o caminho adiado que já existe (`SignalFenceCoalescedDeferred`, a query fica registrada até a operação rodar). O
  `SignalFenceCoalesced` só adia o que não tem slot (o release de QMD com soma, uma closure). E a hipótese de 32.143
  também foi atendida: em `posted`, a Frente pede o fence a cada turno ocioso e a cada checagem drenada que acha
  release esperando fence (`DeferredReleasePending`), não uma vez por suspensão.
- **Alarme.** Em todo modo e sem estatísticas: canal suspenso num acquire nativo por mais de 2 s escreve
  `[AcquireAlarm]`, uma vez por suspensão, com canal, palavra lida (depois de um dreno, só nesse caminho de erro) e a
  última vista, operação e valor esperado, os dois modos, release adiado pendente, o estado do gerente de fences e o
  latch (`none`, `armed`, `lit`). Custo no caminho comum: um relógio por checagem de canal suspenso.
- **Não provado em jogo:** que não haja outra causa. A partida seguinte com `posted,direct` diz: sem travar, ou com o
  alarme apontando o que falta.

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

### 32.147 Relato: XP-1 e XP-2 retirados; XP-4, os dois contadores de teto (codador, 2026-11-23; verificado no código e nos harnesses, não medido em jogo)

- **Retirada.** Saíram `native_acquire_fences=posted` (XP-1, com a correção `57854473`) e `acquire_answer=direct` (XP-2):
  código, modos das políticas, linhas `Posted fence releases` e `Direct acquires`, `env-switches.md`. O nome dos modos agora
  é recusado como desconhecido. Fica o `[AcquireAlarm]` (32.144), sem o release adiado e o latch, que só existiam nos dois.
- **Teto A, draws repetidos** (`RasterizerVulkan::NoteRepeatDraw`; em `PrepareDraw` e, com `render_thread=on`, em
  `TryPostDraw`). Assinatura em três partes: pipeline (`GraphicsPipeline::PipelineHash`); texturas (os endereços dos pools de
  TIC e TSC e o conteúdo da captura de handles, `HandleCapture::ContentHash`, a mesma que o R lê; sem render thread, uma
  captura feita só para isto); buffers (ligações de cbuf, slots de storage lidos da memória por
  `GraphicsPipeline::StorageBindingsHash`, fluxos de vértice com limite e passo, e o índice com formato, primeiro e
  contagem). "Repetido" é estar no conjunto do quadro anterior que teve draws; o quadro é um `TickFrame` do rasterizador.
- **Teto B, command lists repetidas** (`DmaPusher::ProcessCommands`, uma vez por lista ao começar; a retomada depois de um
  acquire não conta de novo): hash das palavras, palavras por quadro, fração das palavras em listas cujo hash estava no
  quadro anterior, e fração das palavras de dados enviadas a métodos de macro (0xE00 em diante, por `ScanList`).
- **Linha** `Repeat ceiling (XP-4)`, grupo `work`, nível `medium`, com a interferência declarada. Desligado: um teste de
  "ligado" por draw e por lista.
- **Lacunas decididas.** (1) O nível de 70% de 32.145 se lê na linha; nada decide sozinho. (2) A assinatura de buffers não vê
  o conteúdo dos buffers, só as ligações: draw "repetido" pode ter dados novos no mesmo endereço. (3) Sem render thread,
  a captura de handles feita para a estatística toma a trava do cache de buffers por draw. (4) As listas com palavras
  escritas pela GPU entram pelo mesmo `ProcessCommands`, com as palavras compostas.
- **Testes:** `repeat_ceiling.cpp` (três casos, `clear-cover-harness`) e oito mutantes `rc-*`, mortos.

