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
| SP | pipeline sem parada global: entrega ordenada, acquire respondido pelo E, listas sem leitura de volta, corte E/R | `bloqueado` para fechar o desenho (SP-B1 a B4); Etapa 0 (sem código) com o usuário | 32.116–32.117 |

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

### 32.94 Delta final do Bloco Crítico 3 (`BC3-B5`, `BC3-B6`, `BC3-D15`, `BC3-D16`) sobre `407e84c` (planejador, 2026-11-21)

Fecha os dois `[B]` restantes de `32.93` (`LW-2b` e `BC3-B1`/`B2`/`B4` já fechados) e incorpora `BC3-D15` e `BC3-D16`:

1. **`BC3-B5` (subidas de geração sob `buffer_cache.mutex`, thread por sítio e teste sob TSan):**
   - **Entrada única sob trava no `BufferCache`:** `BufferCache::NoteGuestWrite(DAddr device_addr, u64 size)` — pré-condição: `buffer_cache.mutex` já tomado; chama `memory_tracker.RaiseDirtyGenerationRange(device_addr, size)`.
   - **Sítio 1 — `maxwell_dma.cpp:107` (`remap_const` de 1–2 B, roda em `E` — ou na Frente sem split):** chama novo método `RasterizerInterface::NoteDirectGuestWrite(DAddr addr, u64 size)` (no-op em null/OpenGL; em `RasterizerVulkan`, toma `std::scoped_lock lock{buffer_cache.mutex}` + `VideoCommon::RenderThread::CacheLockMark` (`PD2-E4-B2`) e chama `buffer_cache.NoteGuestWrite(addr, size)`).
   - **Sítio 2 — download de buffer do cache de texturas (`texture_cache.h:1355`, roda na thread de fences dentro de `FenceManager::PopAsyncFlushes`, `fence_manager.h:327–332`, onde `buffer_cache.mutex` e `texture_cache.mutex` já estão tomados):** sem acoplamento direto entre os caches — `FenceManager::PopAsyncFlushes` passa a `TextureCache::PopAsyncFlushes` um gancho de escrita (ex.: `[this](DAddr addr, u64 size) { buffer_cache.NoteGuestWrite(addr, size); }`), invocado para cada faixa escrita por `WriteBlockUnsafe` sob o `buffer_cache.mutex` já mantido pelo `FenceManager`.
   - **Sítios internos do `BufferCache`** (`InlineMemory`, `CachedWriteMemory` ramo de upload, `DownloadMemory`, `ClearBuffer`, `CopyBuffer`): rodam em `E`/`R` já sob `buffer_cache.mutex` e chamam `NoteGuestWrite(addr, size)`.
   - **Teste obrigatório sob TSan (`frame-stats-harness`):** duas threads concorrentes compartilhando `buffer_cache.mutex` (uma simulando `E`/`R` fazendo lookup/miss de `UniformKeepTable` + `DirtyGenerationSum`, outra simulando a thread de fences / `MaxwellDMA` chamando `NoteGuestWrite`), confirmando `0` data races sob TSan e invalidação imediata do hit após `NoteGuestWrite`.

2. **`BC3-B6` (obrigações de 4.1 da mitigação `keep` + linha de log efetiva):**
   - **Linha de log efetiva (`buffer_cache.h:79–96`):** substituir o ternário `Verify ? "verify" : "on"` por switch exaustivo nos 5 modos (`off`, `on`, `verify`, `keep`, `keep-verify`). Para `keep` e `keep-verify`, o log imprime explicitamente `uniform_stream_reuse=keep` ou `uniform_stream_reuse=keep-verify`, declara que é **mitigação relaxada** e aponta para `docs/draw-path-plan.md 32.92/32.94` (`AGENTS.md` 5.6).
   - **Declaração completa de 4.1 (`planner.md` 5):**
     - *O que fica relaxado e para quem:* para qualquer jogo com `uniform_stream_reuse=keep` selecionado manualmente (padrão `off`), bytes de UBO em página limpa podem ficar velhos caso um escritor fora do inventário atual (`WriteBlockUnsafe`/`Write<T>` em serviços ou caminhos ainda não auditados) modifique a página sem subir `dirty_gen`.
     - *Evidência de que cabe:* o caminho exato (`off`) copia ~16 KiB/draw de uniformes (`5,34 UBOs × 3 KiB`) e custa ~2,0–2,5 ms/quadro em `stage buffers` no Ocarina (`critical-path-study.md` 4, `draw-path-plan.md` 32.35), enquanto `keep` opera em ~4,3 KiB no L1 com bypass `8/64` e `keep-verify` em RAM para auditar `verify_mismatches == 0` antes de qualquer promoção.

3. **`BC3-D15` e `BC3-D16`:**
   - Em `MemoryReadView` (`src/video_core/macro_turing.h`), restringir o construtor `template <class F> MemoryReadView(F&)` com `requires (!std::is_same_v<std::remove_cvref_t<F>, MemoryReadView>)` para preservar o construtor de cópia trivial em lvalues não-`const` (`BC3-D15`).
   - Confirmado (`BC3-D16`): a marcação de `GpuModified` em `E` nos destinos do WFI pertence ao Bloco 2 (`32.88`), e `keep` não entra no Combo até isso estar verificado na revisão do diff do Bloco 2.

### 32.95 Parecer do delta final do Bloco Crítico 3 (32.94) sobre `e4a0ed7` (revisor, 2026-11-21)

**Veredito:** aprovado. [B] abertos: nenhum. O desenho do Bloco Crítico 3 que vai ao codador é `32.89`, com os ajustes
de `32.92` e `32.94` (que prevalecem onde mudam algo). Por BC3-D14, ele só vai depois que o relato `32.88` do Bloco 2
entrar no `dev`.

- **BC3-B5, fechado.** `NoteGuestWrite` exige a trava. No `maxwell_dma.cpp:107`, a entrada toma `buffer_cache.mutex`
  com `CacheLockMark`, que é o padrão de `PD2-E4-B2`. Não precisa de catch-up: R não faz bind de UBO de draw postado, e
  nos corpos emprestados E está parado. O gancho de texturas roda dentro de `FenceManager::PopAsyncFlushes`, que é o
  único chamador de `TextureCache::PopAsyncFlushes` (`fence_manager.h:327–332`) e já tem as duas travas tomadas.
- **BC3-B6, fechado.** O log nomeia os cinco modos e marca `keep` como relaxado. A declaração de 4.1 diz o que fica
  relaxado, para quem, a evidência, o padrão `off`, a volta ao exato e o que derruba a mitigação (`verify_mismatches`).
- **[D] BC3-D17:** o teste sob TSan tem de usar o `MemoryTrackerBase` e a `UniformKeepTable` reais, com só o mutex e as
  threads simulados, para que a corrida coberta seja a do código de produção. A evidência "~2,0–2,5 ms/f" é a projeção do
  estudo. O valor medido é o span `stage buffers` de `103726` (7,4%, ~3,3 ms/f), e cabe citá-lo no relato.
- **Conferir no diff:** os 4 sítios de `MemoryRead`, todo uso de `params` em `FrontRunMacro`/`FrontRunOnBack`, o
  bypass antes das consultas ao rastreador, as subidas de geração com um teste cada, e BC3-D16 no diff do Bloco 2.

**Rodou:** só leitura (32.94 e o código citado). **Não rodou:** harnesses e mutantes (desenho).

### 32.96 Desenho do Bloco Crítico 4 (`QC-1` + `TC-M1`) — corte de alocações e teto de `R` (planejador, 2026-11-21; sobre `8f53535`)

**Objetivo (medido no perfil `103343`, `critical-path-study.md` 4 — Gargalo 4):** atacar os dois maiores custos estruturais de **`R` (`GPURender`)** que também rodam em **`E` na Base+`pin`** (sem mover `DispatchCompute` ainda — `PD2-COMPUTE` aguarda o A/B dos Blocos 1–3 para confirmar se `E` segue mais lento que `R`):
1. **`QC-1` (`2,08%` de `R` = `~0,59 ms/f` em `103343` + liberações na `GPUFencingThread`):** eliminar 100% das alocações de heap por `CounterReportAt` (`55.000/s`) em `QueryCache` + `FenceManager`.
2. **`TC-M1` (`8,36%` + parcela de `5,91%` de `R` = `~2,4–3,4 ms/f` em `103343`):** eliminar re-decodificação/alocação/destruição do `DescriptorCache` nas tabelas de textura em buffer e encolher `CompactTextureTable::Build` para caber em L1d (`32 KiB`).

**Ordem:** `QC-1` toca `fence_manager.h` (também editado no Bloco 3, `32.94`); portanto o Bloco Crítico 4 entra no codador **após** o Bloco 3 (rótulos `32.88` do Bloco 2 e o do Bloco 3 seguem livres). Nenhuma armadilha de `critical-path-study.md` 7 é tocada.

#### 1. Commit 1 — `QC-1`: zero `operator new` por report em `QueryCacheBase::CounterReportAt` e `FenceManager` (contrato)
- **Evidência medida no perfil `103343` (`GPURender`):** `CounterReportAt` (`6,55%` de `R`) gasta **`1,12%` em `operator new`** (captura de `56 B` em `query_cache.h:342`, que **estoura** o SBO de **`48 B`** do `std::function<void()>` do MSVC x64 — verificado em `xFritchx/src/video_core/query_cache/query_cache.h:920`) **mais `0,96%` em `std::deque<std::function<void()>>::emplace_back → operator new`** (no MSVC, `std::deque<T>` com `sizeof(T) > 8` aloca **1 bloco de heap por elemento** — verificado em `xFritchx/src/video_core/fence_manager.h:428`). Além disso, `query_cache.h:334–355` hoje constrói `operation` **antes** do retorno rápido de `Payload` (`:365–384`), descartando-o sem uso.
- **Contrato (`src/video_core/query_cache/query_cache.h`):**
  1. Mover a construção de `operation` para **depois** do ramo de publicação antecipada de `Payload` (`!is_fence && !QueryOrdering && counter_type == QueryType::Payload`, `:365–384`).
  2. Substituir o lambda `compact` (`56 B`) e a chave morta `compact_capture` por uma struct nomeada **`ReportOperation`** de **exatamente `48 B`** (descartando apenas `streamer`, pois `impl->streamers` é um `std::array` fixo preenchido uma única vez no construtor em `query_cache.h:132` e imutável depois — `0` corrida na `GPUFencingThread`):
     ```cpp
     struct ReportOperation {
         QueryCacheBase* cache;
         QueryBase* query_base;
         u8* pointer;
         u8* pointer_timestamp;
         DAddr cpu_addr;
         QueryLocation query_location;
         bool is_synced;
         void operator()() const {
             auto* const streamer = cache->impl->streamers[query_location.stream_id.Value()];
             cache->FinishCounterReport(is_synced, streamer, query_base, query_location, pointer, pointer_timestamp,
                                        cpu_addr >> Core::DEVICE_PAGEBITS,
                                        static_cast<u32>(cpu_addr & Core::DEVICE_PAGEMASK));
         }
     };
     static_assert(sizeof(ReportOperation) <= 48);
     static_assert(std::is_nothrow_move_constructible_v<ReportOperation>);
     static_assert(std::is_trivially_copyable_v<ReportOperation>);
     ```
     Mantém `pointer`, `pointer_timestamp` e `query_base` resolvidos na thread produtora (idêntico a hoje: **zero** leitura de `device_memory.tracked_entries` nem `slot_queries` na `GPUFencingThread`).
- **Contrato (`src/video_core/fence_manager.h`):**
  1. Trocar `std::deque<std::function<void()>>` por `using OperationList = std::vector<std::function<void()>>;` em `uncommitted_operations`, `pending_operations` (`std::deque<OperationList>`) e `current_operations`.
  2. Adicionar pool reciclado limitado `std::vector<OperationList> spare_operations;` (`kMaxSpareLists = 16`, `kMaxRetainedCapacity = 4096`, `kInitialReserve = 64`):
     - Em `SignalFence` (já sob `guard` quando `can_async_check`): mover `uncommitted_operations` para `pending_operations` e puxar um vetor aquecido de `spare_operations` para o novo `uncommitted_operations` (ou reservar `64` na partida fria).
     - Em `ReleaseThreadFunc` (`can_async_check == true`): após executar todos os `operation()` em `current_operations`, chamar `current_operations.clear()` **fora de `guard`** (destrói callables sem trava) e devolver `current_operations` a `spare_operations` **dentro do `unique_lock lock(guard)` já existente** no topo da iteração seguinte (**zero travas novas e zero aquisições extras de mutex**!). Se `spare_operations.size() >= kMaxSpareLists` ou `capacity() > kMaxRetainedCapacity`, solta fora da retenção.
     - Em `TryReleasePendingFences` (`can_async_check == false`): `operations.clear()` e devolve a `spare_operations` sob a mesma regra de teto.
     - `PendingFenceWork()` segue lendo `!uncommitted_operations.empty()` (idêntico a hoje).
- **Testes + mutantes (`query-publication-harness` / `fence.sh` + `query-segments-harness`):**
  - `static_assert(sizeof(ReportOperation) <= 48 && std::is_nothrow_move_constructible_v<ReportOperation> && std::is_trivially_copyable_v<ReportOperation>)`.
  - Teste sob `O2`, `TSan` e `ASan/UBSan` no `FenceManager` real (`fence_manager_deferred.cpp` + `progress.cpp`): (a) 1.000 ciclos de `SyncOperation`/`SignalFenceCoalescedDeferred` + `SignalFence` em regime estacionário com callables pequenos (≤ SBO da libstdc++ no TU de contagem de alocações) comprovando **0 realocações** após warmup; (b) burst > `kMaxRetainedCapacity` não fica retido no pool; (c) concorrência `E` + `GPUFencingThread` sob TSan com 0 data races; (d) mutante removendo reciclagem ou quebrando ordem FIFO das operações tem de falhar.

#### 2. Commit 2 — `TC-M1`: `HandleTableCache<4>` in-place + `cacheable` exato + `DecodeTableElements` içado + `SlotMemo` em L1d (localizada/contrato)
- **Quatro defeitos verificados no código real (`vk_graphics_pipeline.cpp:1041–1098, 2088–2151`, `buffer_texture_record.h:219–281`, `compact_texture_table.h:83–88`) que explicam `8,36%` + parcela de `5,91%` de `R` (`~2,4–3,4 ms/f`):**
  1. **Bug de `cacheable` falso (`vk_graphics_pipeline.cpp:1061, 2113`):** `prepare_buffer_table` lê `span = min(source.size, desc.count * stride + max(offset, stride) + 8)`, mas `decoded.cacheable` exigia `desc.count * stride + max(offset, stride) + 8 <= buffer_texture_view.size()`. Sempre que `source.size` do buffer em execução era menor que a conta máxima do shader (`desc.count * stride + ...`), `buffer_texture_view` tinha **100% de `source.size`** (nenhum elemento lê além de `source.size`, pois `ClassifyTableElement` devolve `OutsideBuffer` antes de ler), mas `cacheable` ficava **`false`** — re-decodificando e reconstruindo a tabela em **100% dos draws** mesmo sem mudança de bytes!
  2. **Cache de 1 via + destruição do `DescriptorCache` no miss (`vk_graphics_pipeline.cpp:1054,1095,2106,2147`):** só 1 tabela por `&desc` (DP0 em `findings.md` mediu **54% com 1 via vs 70% com 4 vias** no Ocarina; 23–30% vs 45% no FE), e cada miss criava `BufferTextureHandles decoded` novo na pilha (8 alocações de `std::vector`) e fazia `*cached = std::move(decoded)`, **apagando `cached->compact.descriptor_cache`** e inutilizando `PatchCompactElements` (`pipeline_helper.h:508`) em todas as tabelas em buffer!
  3. **Invariantes recalculadas por elemento em `DecodeTableElements` (`buffer_texture_record.h:219–281`, `4,30%` de `R` / `3,39%` self):** `ClassifyTableElement` percorria `source.exclusions` duas vezes (validando `InvalidExclusion` e recalculando `element_end`) e checava limites do buffer em **cada um dos 256–1.024 elementos**, além de chamar lambda indireto `read_buffer_texture_word` com cheque de limite por palavra.
  4. **`SlotMemo` estourando L1d em `CompactTextureTable::Build` (`compact_texture_table.h:83–88`, `2,62%` de `R`):** `2048×12 + 256×12 + 4096×16 = 91 KiB` (~2,8× o L1d de `32 KiB` do Ryzen 5700X).
- **Contrato (sem nenhuma estrutura lenta: zero `std::unordered_map`, zero alocação no caminho quente, 100% DOD em L1):**
  1. **Novo cabeçalho puro `src/video_core/texture_cache/handle_table_cache.h` (`HandleTableCache<kWays = 4>`):**
     - Mantém `std::deque<Group>` (estabilidade de ponteiro para `CompactTextureBlock::table`, 1 `Group` por `&desc` distinto — varredura linear de 1–4 ponteiros).
     - Cada `Group` tem `std::array<Entry, 4>` (vias preenchidas sob demanda; se `view.size() > kMaxMultiWayBytes` = `64 KiB`, usa apenas via 0 para limitar RAM).
     - **Sem vetores mortos `handles`/`excluded` em `Entry`** (verificado via `rg`: nunca lidos após `compact.Build`; ficam em `thread_local` scratch reutilizado no miss).
     - **Pré-filtro por hash de 64 bits (`CityHash64`):** calcula `bytes_hash` uma vez sobre `view`; nas 4 vias compara `cacheable`, `bytes_hash`, `bytes.size()`, `source`, `count`, `via_header_index`, `tic_limit`, `tsc_limit` e só faz `std::memcmp` quando todos batem (evita 4 `memcmp` completos).
     - **Regra exata de `cacheable` (sem overflow `u64`):** usando `element_end` já validado (`max(source.offset + 4, max_active_exclusion(field.offset + 4))`), `needed = (desc.count == 0) ? 0 : min(u64{source.size}, saturating_add(u64{desc.count - 1} * source.stride, element_end))`; `cacheable = (needed <= view.size())`.
     - **Atualização in-place e segura contra exceção no miss:** decodifica primeiro para `thread_local` scratch (`decode_handles`, `decode_excluded`). Se `decode.invalid_exclusion`, lança `Shader::RuntimeError` **antes** de tocar o slot LRU (zero corrupção). Só após decodificação válida atualiza o slot LRU **in-place** (`slot.bytes.assign(...)` mantendo capacidade + `slot.compact.Build(...)` mantendo capacidades e **preservando `slot.compact.descriptor_cache`** com `current = false` para `PatchCompactElements` em `pipeline_helper.h:508`, onde `patchable` também verifica `cache.rescaled_elements.size() == desc.count`).
     - Usado igualmente em `ConfigureImpl` (`:1041,:1318`) e `ConfigureSplitImpl` (`:2093,:2418`), sob a mesma propriedade exclusiva do lado de texturas (`DrawSides::Site::PipelineHandleCache`).
  2. **Decodificação içada (`src/video_core/texture_cache/buffer_texture_record.h`):**
     - Função pura `PrepareTableLayout(u32 count, const Shader::BufferTextureSource& source, u64 size)` valida `InvalidExclusion` **uma vez** fora do laço, calcula `element_end`, compacta as exclusões ativas (`active_count <= 4`) e calcula `in_bounds_count` (elementos `>= in_bounds_count` são `OutsideBuffer` direto, preservando a ordem exata de `on_null`).
     - `DecodeTableElementsFromBytes(..., std::span<const u8> bytes, ReadWord&& fallback_read, ...)` lê direto via `std::memcpy(&word, bytes.data() + offset, 4)` quando `in_bounds_count == 0 || (u64{in_bounds_count - 1} * source.stride + element_end) <= bytes.size()`, com laço interno especializado para `active_count == 0` (sem testar exclusões por elemento). Mantém `ClassifyTableElement` intacta como oráculo.
  3. **`SlotMemo` compacto em L1d (`src/video_core/texture_cache/compact_texture_table.h`):**
     - Entradas de `8 B` (`u32 key; u16 generation; u16 slot;`) quando `handles.size() < 0x8000` (e fallback seguro para tabelas `>= 32.768` elementos): `tic_slots` `1024 × 8 B = 8 KiB`, `tsc_slots` `128 × 8 B = 1 KiB`, `pair_slots` (`key = tic_slot | (tsc_slot << 16) | (excluded << 31)`) `2048 × 8 B = 16 KiB` → **`25 KiB` totais** (< `32 KiB` L1d, queda de 3,6× vs `91 KiB`!).
- **Testes + mutantes (`frame-stats-harness` + `native-shader-harness/ir_suite.sh`):**
  - Diferencial `DecodeTableElementsFromBytes` vs `ClassifyTableElement` elemento a elemento cobrindo os 5 `TableElementOutcome`s (0 exclusões, múltiplas exclusões, `InvalidExclusion`, `OutsideBuffer`, `HandleOutsideLimits`, `bytes` truncado com fallback, `count == 0`, overflow de `offset`/`stride`).
  - `HandleTableCache<4>`: alternância de 4 tabelas (4/4 hits, `descriptor_cache` mantido `current == true`), 5ª tabela evicta LRU in-place preservando `descriptor_cache` (`current == false`, `words`/`keys` preservados, 0 realocações após warmup), tabela com `source.size < count * stride` dando `cacheable == true` (hit na 2ª chamada!), tabela `> 64 KiB` restrita à via 0, e `InvalidExclusion` deixando o slot LRU intacto.
  - `CompactTextureTable::Build`: equivalência exata de `element_tics`, `unique_tics`, `unique_tscs`, `pairs`, `element_pairs` e wrap de geração `u16` (`65.536` builds consecutivos sem colisão fantasma!).
  - Mutantes: pular validação `InvalidExclusion`, usar `cacheable` antigo (`source.size < count * stride`), zerar `descriptor_cache` no miss e quebrar wrap de geração `u16` têm de falhar por asserção.

#### 3. Protocolo de A/B Windows e condições de parada ("Pare se")
- **Ordem de medição (`measurement.md`, sacada do Ocarina, e conferência no FE):**
  1. `QC-1`: comparar perfil sem stats (espera-se zerar `operator new`/`std::deque::emplace_back` sob `CounterReportAt` em `R` e na Base) e rodar sob `Accurate` + `Low` sem regressão de queries/imagem.
  2. `TC-M1`: conferir `CompactTextureStats` (`reused / (reused + decoded)`, `descriptor_hits`, `descriptor_patches`, `unique_views`/`pairs` sem inflação no FE) e perfil de `R` sem stats (`DecodeTableElements` + `CompactTextureTable::Build` + `PushImageDescriptors`).
  3. **Pare se:** `TC-M1` não derrubar `DecodeTableElements + Build` em ≥ 50% no perfil de `R`, ou inflar `unique_views`/`pairs` em > 2% no FE (sinal de colisões no `SlotMemo` de 1024 TICs — nesse caso subir só `tic_slots` para `2048` mantendo 8 B = `33 KiB`).
- **Fora do Bloco 4 por enquanto:** `PD2-COMPUTE` (`DispatchCompute` em `R`) só abre desenho depois que o A/B dos Blocos 1–3+4 mostrar se `E` ainda é mais lento que `R`.

### 32.99 Parecer do desenho do Bloco Crítico 4 (32.96) sobre `36b0443` (revisor, 2026-11-22)

**Veredito:** aprovado. [B] abertos: nenhum. Conferi no código o desperdício do `operation` antes do retorno de
`Payload` (`query_cache.h:334–384`), os `streamers` fixos desde o construtor (`:131–135`), o `deque` em
`fence_manager.h:285,353–354`, a regra antiga de `cacheable` e o `*cached = std::move(decoded)` que apaga o
`descriptor_cache` (`vk_graphics_pipeline.cpp:1061,1095,2113,2147`). O limite de 48 B é o do callable: o espaço inline
de 56 B do MSVC inclui o ponteiro de vtable da implementação, por isso a captura de 56 B aloca.

- **[D] BC4-D1 (Fenômeno 2, `critical-path-study.md` 2):** no Combo, R espera E (17,0 contra 26,8 ms/f). Cortar R rende
  0× no quadro até que E caia ao nível de R. Na Base+`pin`, os dois itens rodam em E e rendem. Alternativa: o A/B julga
  o ganho na Base+`pin` pelo tempo de quadro e pela cauda. No Combo, só exigir que não haja regressão. O "Pare se" pelo
  perfil de R sozinho não decide.
- **[D] BC4-D2 (`TC-M1`, caminho de hit):** o hash `CityHash64` da view a cada chamada, seguido de `memcmp` quando o hash
  bate, lê os bytes duas vezes no hit. Hoje há um `memcmp` só. Com 54–70% de hits e grupos de uma via comuns, o hit fica
  mais caro. Alternativa: `memcmp` primeiro na via mais recente; o hash só para escolher entre as outras.
- **[D] BC4-D3 (`QC-1`, threads):** `SyncOperation` e `SignalFenceCoalescedDeferred` escrevem em
  `uncommitted_operations` sem `guard`. Isso só é seguro porque `RasterizerVulkan` faz `CatchUpRender` antes de cada
  entrada (`vk_rasterizer.cpp:3843–3864`) e R escreve dentro dos pacotes. O desenho cita essa serialização, e o teste com
  TSan inclui o produtor em R, não só E e a thread de fences.
- **[D] BC4-D4 (`QC-1`, política):** a `ReportOperation` única tira a escolha de `ring_shortcuts` sobre a captura
  (`query_cache.h:330–354`). O efeito é o mesmo, porque `early_page` e `early_offset` vêm de `cpu_addr`. Atualizar
  `env-switches.md` (o item 3 de `ring_shortcuts`) no mesmo commit.

**Rodou:** só leitura (32.96 e o código citado). **Não rodou:** harnesses e mutantes (desenho).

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
