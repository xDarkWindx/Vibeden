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

### 32.65 Revisão crítica do Bloco Crítico 1 contra o estudo de caminho crítico e fechamento corrigido (`BC1-B2` + `BC1-TRAP-1..5`) (planejador, 2026-11-21; sobre `fb404cc`, substitui `32.62` e `32.64` no registro)

A pedido do usuário, auditei no código real e contra `docs/critical-path-study.md` todo o desenho do Bloco Crítico 1 (`32.60`, `32.62`, `32.64`) feito pelo modelo mais barato. Além de fechar **`BC1-B2`** (`32.63`), encontrei **cinco armadilhas graves (`BC1-TRAP-1` a `BC1-TRAP-5`)** que fariam o Bloco Crítico 1 **cair exatamente no mesmo erro estudado em `critical-path-study.md`** (devolver o ganho de `PD2-CARRY` e `PD2-SYNC-DIRTY` em dezenas de milhares de pacotes avulsos, chamadas a `SamplesPressure(true)` e `SyncViewEngine()` reentrantes, ou deixar de eliminar o maior sítio de `Park` em `query`).

#### 1. As 5 armadilhas encontradas e suas correções (análise completa em `docs/critical-path-study.md` 7.1–7.5)

| Armadilha | Onde falhava em `32.60`/`32.62`/`32.64` | Correção fechada aqui (`critical-path-study.md` 7) |
| --- | --- | --- |
| **`[B]` `BC1-TRAP-1`** (`PD2-CARRY`) | Gancho em todo `GpuSplit::StoreConsumed` (`gpu_split.cpp:292`) rodaria nos `38.907` lotes/s da Frente (`124,2` palavras/lote, `103343`) com `R` ocupado, emitindo ~20–35 mil `PacketKind::CarriedOnly` avulsos/s e devolvendo os pacotes que `PD2-CARRY` existe para cortar (no Vibeden não há `WAITS_E`: `PostsQuery` só aceita `ZPassPixelCount64` e todo dreno da Frente passa por `WaitForRenderAtDrain`). | **Zero flush nos `StoreConsumed` comuns.** `FlushCarriedOnBack()` só roda quando o anel de comandos de `E` esvazia (`available == read_position` em `BackLoopImpl`, `gpu_split.cpp:638`) ou quando a Frente está esperando (`front_waiting` / `front_asks_carried` em `StoreConsumed` + `has_pending_carried` verificado em `WaitForRenderAtDrain`). |
| **`[B]` `BC1-TRAP-2`** (`PD2-CARRY` + `BC1-B2`) | `32.64` pôs `if (draining_carried) return;` só em `DrainCarriedOnEngine()`, mas quando `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)` reentra em `CatchUpRender` (`vk_rasterizer.cpp:1339-1351`), o `CatchUpRender` interno continua rodando `SyncViewEngine()`, `MarkCaughtUp()` e `capped_ticks.Advance()` para cada report drenado (inclusive quando a drenagem partiu de `GateOnEngine` ou `GuardStreamWrite`, que não queriam chamar `SyncViewEngine()`). | Além de `CarriedQueue::Drain` retirar toda a fila para uma cópia local antes da 1ª op e levantar `draining_carried = true` (`BC1-B2`), **`CatchUpRender` retorna no topo quando `render_thread_on && posted_draws->draining_carried`** (incrementando `RV::checks.carried_drain_reentries` sob `BackStats`). |
| **`[B]` `BC1-TRAP-3`** (`PD2-SYNC-DIRTY`) | `RefreshIfCaughtUp` chamava `Refresh(pressure(true))` em **toda** operação (`172.000/s`) em que `valid && caught_up` fosse verdadeiro. Como `R` fica `63,4%` ocioso, `E` chamaria `SamplesPressure(true)` (`ledger.Retire()` + varredura do tail + cópia > 1 KiB) dezenas de milhares de vezes/s mesmo com ampla folga local. | `SamplesPostBudget` só chama `pressure(true)` com `caught_up == true` quando **`needs_refresh == true`** (pós-`CatchUpRender` / `DrainCarriedOnEngine`) **ou sob demanda** quando a reserva atual falharia com a folga local atual ou (em `TryReserveQuery`) gastaria um pacote (`may_seal`). `room` segue limite inferior matemático estrito do `Ledger`. |
| **`[B]` `BC1-TRAP-4`** (`PD2-SYNC-DIRTY` + `PD2-CARRY`) | Em `103343`, `query` foi o maior sítio de `Park` de `E` (`42,2 ms/s`, `951/s`, sendo `2,60%` de `E` em `ResetCounter → CatchUpRender` e `796/s` por `samples room` apesar de `cross 0/s`). Além de `L4-D14`, `SamplesPostBudget` descontava `--room.slices` em todo draw (`59,8k/s`) e em todo reset (`54,7k/s`), esgotando `254` slices ~450 vezes/s, enquanto `ResetTail` no `Ledger` real (`sample_segments.h:411-419`) zera `slices = 0` quando `!TailHasReport()` (`Discard`) e não gasta slice quando `LastStepIsZeroing()` (`AlreadyZero`). | `SamplesPressure` carrega `tail_has_report` e `last_is_zeroing` do `Ledger` ($O(1)$). Em `TryReserveReset()`: se `!room.tail_has_report` (superconjunto estrito → `Discard`), restaura `room.slices = MaxSlices` sem gastar slice; se `room.last_is_zeroing` (`AlreadyZero`), aceita sem gastar slice; só desconta `--room.slices` quando `tail_has_report && !last_is_zeroing`. |
| **`[D]` `BC1-TRAP-5`** (`PD2-SYNC-DIRTY`) | `32.60`/`32.62` incrementavam `view_epoch` em `CallMethod` **e** em `ProcessDirtyRegisters` (duplicado no funil, que já alimenta `written_words`). | Incrementar `++view_epoch` uma vez na entrada de `CallMethod`, `CallMultiMethod`, `ApplyQuietMacroWrite`, `SetConditionState`, `NoteDirectWrite` e `NoteHleMacroFields`. |

---

#### 2. Especificação fechada e unificada dos 4 commits do Bloco Crítico 1 (fonte única para o revisor e o codador)

**Classes:** Commit 0 (`BC1-0`): `mecânica`; Commit 1 (`PD2-SYNC-DIRTY`): `contrato`; Commit 2 (`PD2-RT-MEMO`): `localizada`; Commit 3 (`PD2-CARRY`): `contrato`.

##### 2.1 Commit 0 — `BC1-0` (mecânica): higiene de 32.58–32.59 (`L4-D18`, `L4-D19`, `AUD-D8`)
- `src/video_core/render_view.h`: declarar `enum class SealCause : std::uint8_t` e `enum class OtherWait : std::uint8_t` (renomeando `ProgressCap` → `EngineGate`, texto `"engine gate"`) **antes** de `CheckSnapshot` e `CheckCounters`; substituir os 4 literais `5` em `other_wait_ticks` e `samples_seals_posted` por `static_cast<std::size_t>(OtherWait::Count)` e `static_cast<std::size_t>(SealCause::Count)`.
- `src/video_core/back_thread_stats.cpp:301`: calcular `seal_alarm` iterando `0..SealCause::Count` com `VideoCommon::RenderView::SealOnRenderIsDefect(static_cast<SealCause>(i))`.
- `src/video_core/buffer_cache/buffer_cache.h:2744`: em `RecordListedPageCopies`, quando pular por `unordered`, emitir `LOG_ERROR(HW_GPU, ...)` com orçamento (primeiros 8 e potências de 2), independente de `BackStats::Enabled()`.
- `src/tests/video_core/render_view.cpp`: atualizar o texto esperado de `"progress cap"` para `"engine gate"`.

##### 2.2 Commit 1 — `PD2-SYNC-DIRTY` (contrato): pular `SyncViewEngine` e `SamplesPressure` redundantes + `BC1-TRAP-3/4/5` + `L4-D14/D15/D17`
- **`src/video_core/render_view.h`:**
  1. **Fast-path em `RenderView::Pack` (`:218`):** se `!seed && written.Count() == 0`, preenche `out.count = 0; out.overflow = false; out.seed = false; out.raised = {};` e retorna imediatamente sem varrer nem zerar `written.bits` (`PackAtDraw` continua chamando `note_open_writer(written)` **antes** de `Pack`).
  2. **Predicado puro `ShouldSyncView`:**
     ```cpp
     [[nodiscard]] constexpr bool ShouldSyncView(bool r_was_caught_up, bool synced_at_catchup, bool same_bound,
                                                 bool same_epoch, bool need_seed, bool hle_writing,
                                                 std::size_t written_count, bool any_forwarded_flag) noexcept {
         return !(r_was_caught_up && synced_at_catchup && same_bound && same_epoch && !need_seed && !hle_writing &&
                  written_count == 0 && !any_forwarded_flag);
     }
     ```
  3. **`SamplesPressure` e `SamplesPostBudget` (`BC1-TRAP-3`, `BC1-TRAP-4`, `L4-D14`, `L4-D15`, `L4-D17`, `BC1-D3`):**
     - `SamplesPressure` ganha `bool tail_has_report{};` e `bool last_is_zeroing{};`.
     - `SamplesPostBudget` ganha `bool needs_refresh{false};`, `void MarkCaughtUp() noexcept { valid = true; needs_refresh = true; }` e `[[nodiscard]] bool NeedsRefresh() const noexcept { return needs_refresh; }`.
     - `Refresh(const SamplesPressure& pressure)` copia `room = pressure; valid = true; needs_refresh = false;`.
     - **Refresh sob demanda (`BC1-TRAP-3`):**
       - `RefreshIfNeeded(bool caught_up, Pressure&& pressure)`: se `valid && caught_up && needs_refresh`, chama `Refresh(pressure(true))`.
       - Em `TryReserveDraw(caught_up, pressure)` e `TryReserveClear(caught_up, pressure)`: primeiro chama `RefreshIfNeeded(caught_up, pressure)`. Se `!HasStepRoom()` (`!valid || needs_refresh || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin`) e `valid && caught_up`, chama `Refresh(pressure(true))` para recuperar recursos aposentados por `R`; em seguida executa `TryReserveStep()` (que exige `HasStepRoom()`, faz `--room.slices; --room.bank_slots; room.last_is_zeroing = false;`).
       - Em `TryReserveReset(caught_up, pressure)` (`BC1-TRAP-4`): primeiro chama `RefreshIfNeeded(caught_up, pressure)`. Se a reserva precisaria falhar (`!valid || needs_refresh || room.packets <= Margin || (room.tail_has_report && !room.last_is_zeroing && room.slices <= Margin)`) e `valid && caught_up`, chama `Refresh(pressure(true))`. Em seguida:
         - Se `!valid || needs_refresh || room.packets <= Margin`, retorna `false`.
         - Se `!room.tail_has_report`: `room.slices = VideoCommon::Samples::MaxSlices; room.last_is_zeroing = false; return true;` (`ResetOutcome::Discard` em `sample_segments.h:414` descarta o tail sem report e zera `slices = 0`).
         - Se `room.last_is_zeroing`: `return true;` (`ResetOutcome::AlreadyZero` em `:415` não gasta slice).
         - Caso contrário: se `room.slices <= Margin` retorna `false`; `--room.slices; room.last_is_zeroing = true; return true;`.
       - Em `TryReserveQuery(address, width, caught_up, pressure)` (`BC1-TRAP-3`, `L4-D15`, `L4-D17`): primeiro chama `RefreshIfNeeded(caught_up, pressure)`. Calcula `may_seal = !room.regions_known || room.regions_overflow || MayCross(address, width)`. Se `(!valid || needs_refresh || room.packets <= Margin || room.reports <= Margin || may_seal)` e `valid && caught_up`, chama `Refresh(pressure(true))` e recalcula `may_seal`. Em seguida:
         - Se `!valid || needs_refresh || room.packets <= Margin || room.reports <= Margin`, retorna `false`.
         - Se `may_seal`, faz `--room.packets;` (senão incrementa `samples_reports_no_packet` no chamador / retorno).
         - Faz `--room.reports; room.tail_has_report = true; room.last_is_zeroing = false;`.
         - Deduplicação (`L4-D15`): só anexa `{address, width}` em `room.regions` se ainda não existir em `room.regions[0..room.region_count)` (se `region_count == MaxSampleRegions` e não existir, marca `room.regions_overflow = true`).
     - Contadores em `CheckCounters`/`CheckSnapshot`: `sync_view_skipped` (impresso na linha `Render thread`) e `samples_reports_no_packet` (impresso em `FormatSamplesSeals`: `reports without packet X/s`).
- **`src/video_core/renderer_vulkan/vk_query_cache.cpp` (`SamplesStreamer::Pressure`, `:221`):**
  - Preenche `pressure.tail_has_report = ledger.TailHasReport();` e `pressure.last_is_zeroing = ledger.LastStepIsZeroing();`.
  - Em `with_regions`, deduplica `{address, width}` ao popular `pressure.regions` (`L4-D15`).
- **`src/video_core/engines/maxwell_3d.h` e `maxwell_3d.cpp` (`BC1-TRAP-5`, `BC1-D4`):**
  - `u64 view_epoch{1};` com getter `u64 ViewEpoch() const noexcept { return view_epoch; }`.
  - Incrementar `++view_epoch;` em `CallMethod`, `CallMultiMethod`, `ApplyQuietMacroWrite`, `SetConditionState`, `NoteDirectWrite` e `NoteHleMacroFields` (cobrindo toda mutação fora de `written_words` lida por `Fill`).
- **`src/video_core/renderer_vulkan/vk_rasterizer.cpp`:**
  - `RenderViewState` guarda `bool synced_at_catchup{false}; const Tegra::Engines::Maxwell3D* synced_bound{nullptr}; u64 synced_epoch{0};`.
  - `SyncViewEngine()` atualiza `v.synced_at_catchup = true; v.synced_bound = maxwell3d; v.synced_epoch = maxwell3d->ViewEpoch();`.
  - `AttachViewEngine`, `TryPostDraw`, `EndPostedPacket` e `LendDraw` limpam `render_view->synced_at_catchup = false;`.
  - Em `CatchUpRender` (`:1317-1352`): guarda `const bool was_caught_up = render_thread->CaughtUp();` antes do `if (!was_caught_up)`. Dentro de `if (render_thread_on)`: avalia `ShouldSyncView(was_caught_up, render_view->synced_at_catchup, render_view->synced_bound == maxwell3d, maxwell3d != nullptr && render_view->synced_epoch == maxwell3d->ViewEpoch(), render_view->need_seed, maxwell3d != nullptr && maxwell3d->hle_writing, render_view->written.Count(), (maxwell3d->dirty.flags & render_view->forwarded_bits).any())`; se `true`, chama `SyncViewEngine()`, senão incrementa `RV::checks.sync_view_skipped`. Em seguida chama `samples_budget.MarkCaughtUp()` (zero chamada a `SamplesPressure` em `CatchUpRender`).
  - Em `BeginPostedPacket` (`:1796`, `BC1-D3`): se `samples_budget.NeedsRefresh()`, chama `samples_budget.RefreshIfNeeded(render_thread->CaughtUp(), SamplesPressureSource())` antes de postar pacotes que não passam por `TryReserve*` (`FragmentBarrier`, `EndConditionalRendering`).
- **Testes e mutantes (`src/tests/video_core/render_view.cpp`):** `ShouldSyncView` (todos os 8 argumentos), `Pack` vazio sem tocar `bits`, `MarkCaughtUp` + `BC1-D3`, `BC1-TRAP-3` (não chama `pressure` quando `needs_refresh == false` e há folga sem cruzamento; chama quando `needs_refresh == true` ou na baixa / cruzamento), `BC1-TRAP-4` (`Reset` sem report recupera `MaxSlices` e `Reset` duplicado não gasta slice; diferencial de 40 seeds × 3.000 ops contra o `Ledger` real confirmando 0 drains e `InFlight() < MaxPackets`).

##### 2.3 Commit 2 — `PD2-RT-MEMO` (localizada): cache por geração em `NoteRenderTargets` + `RenderTargetKey` enxuto (`BC1-D6`)
- **`src/video_core/render_pages.h`:**
  - Classe pura `MarkedRangeCache` (64 entradas, endereçamento direto por hash de `(memory, gpu_addr, size)`, ~1,5 KiB no L1) com `enum class LookupOutcome : std::uint8_t { Hit, MissCold, MissCollision }`:
    - `[[nodiscard]] bool Prepare(std::uint64_t generation) noexcept`: se `generation != current_generation`, zera as entradas, atualiza `current_generation = generation` e retorna `true` (houve reset de geração); senão retorna `false`.
    - `[[nodiscard]] LookupOutcome Lookup(const void* memory, std::uint64_t gpu_addr, std::uint64_t size) const noexcept`: retorna `Hit`, `MissCold` (slot vazio) ou `MissCollision` (slot ocupado por outra tupla).
    - `void Insert(const void* memory, std::uint64_t gpu_addr, std::uint64_t size) noexcept`: escreve a tupla no slot.
- **`src/video_core/renderer_vulkan/vk_rasterizer.cpp` (`PostedDraws::NoteRenderTargets`, `:521-620`):**
  - `RenderTargetKey::Matches` e `Take` comparam/copiam primeiro `rt_control`, `zeta_enable`, `msaa`, depois só `regs.rt[0..min(rt_control.count, NumRenderTargets))` e só `zeta`/`zeta_size` quando `zeta_enable != 0`.
  - No miss de `rt_key`, chama `if (rt_cache.Prepare(generation) && BackStats::Enabled()) RV::CheckCounters::Add(RV::checks.rt_mark_range_gen_resets, 1);`.
  - Para cada alvo ativo (cor e zeta), consulta `rt_cache.Lookup(&memory, addr, size)`: em `Hit`, pula `GetSubmappedRange` + `MarkRenderTarget` (contando `rt_mark_range_hits`); em `MissCollision`, conta `rt_mark_range_collisions`, traduz e empilha `{addr, size}` num array local `pending_ranges` (até 9 entradas).
  - **Somente após** `!uncertain && RP::GuardStable(generation, memory.CommandMapGeneration())`, insere `pending_ranges` em `rt_cache.Insert(...)`.
- **Testes e mutantes (`src/tests/video_core/render_view.cpp`):** `[render-pages]` cobrindo `Hit`, `MissCold`, `MissCollision`, reset em `Prepare(new_gen)` e não-inserção quando `GuardStable` falha.

##### 2.4 Commit 3 — `PD2-CARRY` (contrato): `CounterReset` e `CounterReport` carregados no próximo pacote (`BC1-B1`, `BC1-B2`, `BC1-TRAP-1`, `BC1-TRAP-2`)
- **`src/video_core/render_view.h`:**
  - `enum class CarriedKind : std::uint8_t { ResetCounter, Query };`
  - `struct CarriedQueryArgs { std::uint64_t address{}; QueryType type{}; QueryPropertiesFlags flags{}; std::uint32_t payload{}; std::uint32_t subreport{}; };`
  - `struct CarriedOp { CarriedKind kind{CarriedKind::ResetCounter}; CarriedQueryArgs query{}; };`
  - `CarriedQueue<std::size_t Capacity = 8>` (`256 B`, `BC1-D5`) com `Empty()`, `Full()`, `Size()`, `TryPush(const CarriedOp&)`, `TakeAll(CarriedQueue& out)` (copia os elementos ativos e zera a fila de origem antes de retornar) e `template <class Fn> std::size_t Drain(bool& draining_guard, std::atomic<std::uint64_t>& reentry_counter, Fn&& execute)`:
    - **Contrato de reentrância (`BC1-B2` + `BC1-TRAP-2`):** se `draining_guard` já é `true`, incrementa `reentry_counter` e retorna `0` imediatamente. Caso contrário, se `Empty()`, retorna `0`. Senão, seta `draining_guard = true` (restaurado por guard no destrutor), **retira toda a fila para uma cópia local (`CarriedQueue local; TakeAll(local);`) antes de executar a primeira op**, executa `execute(local.ops[i])` para `i = 0..local.count - 1` em ordem FIFO e retorna `local.count`.
  - `PacketKind::CarriedOnly` adicionado a `enum class PacketKind`.
  - Contadores em `CheckCounters`/`CheckSnapshot`: `carried_in_draws`, `carried_in_clears`, `carried_in_other`, `carried_alone`, `carried_drained_on_e`, `carried_drain_reentries` (impressos na linha `Render thread`).
- **`src/video_core/renderer_vulkan/vk_rasterizer.cpp`:**
  - `PostedSlot` ganha `VideoCommon::RenderView::CarriedQueue<> carried{};`.
  - `PostedDraws` ganha `VideoCommon::RenderView::CarriedQueue<> pending_carried{};`, `bool draining_carried{false};` e `std::atomic<bool> has_pending_carried{false};` (atualizado com `memory_order_release` sempre que `pending_carried` transita entre vazio e não-vazio).
  - `TryPostReset` e `TryPostQuery`: validam `samples_budget.TryReserve*(!HasUnplayedWork(), SamplesPressureSource())` e (para `Query`) `posted_draws->marks.MarkQuery(...)` no aceite. Se `pending_carried.Full()`, primeiro emitem um pacote `PacketKind::CarriedOnly` (`FlushPendingCarriedAsPacket()`, que usa `BeginPostedPacket()`, move `pending_carried` para `slot->carried`, **não** chama `render_view->Fill`, posta para `R` e conta `carried_alone`). Em seguida dão `pending_carried.TryPush(...)` e setam `has_pending_carried.store(true, release)`.
  - `TryPostDraw` e `EndPostedPacket`: **somente após** todos os retornos antecipados (`return false`), imediatamente antes de `render_thread->Post(...)`, movem `posted_draws->pending_carried.TakeAll(slot.carried)` (limpando `has_pending_carried.store(false, release)`) e contam `carried_in_draws` / `carried_in_clears` / `carried_in_other`.
  - Em `R` (`PlayDraw` e `PlayOutsideDraw`): `PlayCarried(slot)` executa `slot.carried` em ordem FIFO no início do pacote (dentro de `RP::playing_packet = slot.number` e `RenderCap::Played`). Quando `slot.kind == PacketKind::CarriedOnly`, `PlayOutsideDraw` **não** chama `ApplyViewUpdate(slot.update, engine)`: apenas roda `PlayCarried(slot)` e `MaybeSubmitAfterPlay(slot.number)`.
  - **`DrainCarriedOnEngine()` (`BC1-B1`, `BC1-B2`, `BC1-TRAP-2`):**
    - Usa `posted_draws->pending_carried.Drain(posted_draws->draining_carried, RV::checks.carried_drain_reentries, [&](const RV::CarriedOp& op) { ... })`, limpa `has_pending_carried.store(false, release)` logo após o `TakeAll`, executa `query_cache.CounterReset` ou `query_cache.CounterReportAt` em `E`, e soma o número de ops em `RV::checks.carried_drained_on_e`.
    - **Bloqueio de reentrância em `CatchUpRender` (`BC1-TRAP-2`):** no topo de `CatchUpRender`, logo após `if (!render_thread->OnLender()) { ... return; }`, se `render_thread_on && posted_draws->draining_carried`, incrementa `RV::checks.carried_drain_reentries` (sob `BackStats::Enabled()`) e **retorna imediatamente**! Isso impede que `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)` (ou `Drain → SignalFence`) dispare `SyncViewEngine()`, `MarkCaughtUp()` ou `capped_ticks.Advance()` no meio da drenagem!
  - **Tabela fechada dos 9 leitores de `CaughtUp()` em `vk_rasterizer.cpp` (`BC1-D2`):**
    - `HasUnplayedWork()` = `!render_thread->CaughtUp() || !posted_draws->pending_carried.Empty()`.
    - `:1317` (`CatchUpRender`): `render_thread->CaughtUp()` decide `WaitPlayedSlept`; **depois, incondicionalmente dentro de `if (render_thread_on)` (`BC1-B1`)**, se `!posted_draws->pending_carried.Empty()`, chama `DrainCarriedOnEngine()` **antes** de `ShouldSyncView`/`SyncViewEngine()`, **antes** de `samples_budget.MarkCaughtUp()` e **antes** de `capped_ticks.Advance(...)`.
    - `:1412` (`GateOnEngine`): `render_thread->CaughtUp()` decide `WaitPlayed`; depois, incondicionalmente, se `!posted_draws->pending_carried.Empty()`, chama `DrainCarriedOnEngine()` antes de `FlushPending`.
    - `:1480` (`GuardStreamWrite`): testa `!HasUnplayedWork()` no topo; nos ramos `catch_up()` e `remap_retry()`, após `WaitPlayed(Posted())`, se `!posted_draws->pending_carried.Empty()`, chama `DrainCarriedOnEngine()` (`PD2-E5-B1`).
    - `:1671`, `:1888`, `:1906`, `:1941` (`TryReserveDraw`/`Reset`/`Clear`/`Query`) e `:1796` (`BeginPostedPacket`, `BC1-D3`): passam **`!HasUnplayedWork()`** como `caught_up`.
    - `:1677`, `:1828` (`capped_ticks.Arm`): **mantêm `render_thread->CaughtUp()` cru** (ops carregadas não carimbam ticks no scheduler).
  - **Fronteira `E → Front` e ociosidade de `E` sem explosão de pacotes (`BC1-TRAP-1`):**
    - Em `render_thread.h`: `FlushCarriedHook flush_carried_hook;` (`RenderThread::FlushCarriedOnBack()`).
    - Onde `E` chama `RenderThread::FlushCarriedOnBack()`:
      1. Em `GpuSplit::BackLoopImpl` (`gpu_split.cpp:638`), quando o anel de comandos de `E` esvazia (`available == read_position`, antes do spin de ociosidade);
      2. Em `GpuSplit::StoreConsumed` (`gpu_split.cpp:292`), **exclusivamente dentro de `if (front_waiting.load(std::memory_order_seq_cst))` antes de `consumed.notify_one()`** (ou antes do `consumed.store` quando `front_waiting` já está ativo).
    - E para cobrir a Frente quando `WaitUntil(target)` / `Drain` / `WaitListCutSlow` vê `consumed_cache >= target` antes de `E` chegar ao fim do lote: `front_drain_hook` (`WaitForRenderAtDrain()`, chamado na Frente em `gpu_split.cpp:345, 372, 412`) espera `render_thread->WaitForAllPosted()` **e**, se `posted_draws->has_pending_carried.load(std::memory_order_acquire)` ainda for `true`, seta `front_asks_carried.store(true, release)` (que `StoreConsumed` checa junto com `front_waiting`) ou espera até `E` drenar/postar `pending_carried` no fim do lote atual e `R` terminar (`WaitForAllPosted()`).
    - O que `FlushCarriedOnBack()` faz em `E` quando `!pending_carried.Empty()`: se `render_thread->CaughtUp()`, chama `DrainCarriedOnEngine()` + `samples_budget.MarkCaughtUp()` (zero pacote); senão chama `FlushPendingCarriedAsPacket()` (`PacketKind::CarriedOnly`).
- **Testes e mutantes (`src/tests/video_core/render_view.cpp`):**
  - `CarriedQueue`: FIFO, limite de 8, `TakeAll`.
  - `BC1-B1`: op carregada aceita com `R` em dia + catch-up/empréstimo sem espera → op drena antes do corpo emprestado e próximo `TryReserve*` aceita (mutante que move a drenagem para dentro de `if (!was_caught_up)` falha).
  - `BC1-B2` + `BC1-TRAP-2`: lote de ≥2 ops carregadas cuja execução reentra em `CatchUpRender` / `Drain` (simulando `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)`): cada op executa **exatamente uma vez**, o `CatchUpRender` reentrante retorna no topo sem rodar `SyncViewEngine` nem reentrar na fila, `carried_drain_reentries` conta cada reentrada, e os dois mutantes ("limpa a fila só no fim" e "sem a guarda `draining_carried`") falham.
  - Teste diferencial estendido do `Ledger` (40 seeds × 3.000 ops) exercitando `CarriedQueue` + `DrainCarriedOnEngine` + `CarriedOnly` + `BC1-TRAP-3` + `BC1-TRAP-4`.
### 32.67 Delta de `BC1-B3` (opção (a) estrutural) e decisão de `BC1-D7`/`BC1-D8` sobre `32.66` (planejador, 2026-11-21; sobre `8ddbf2d`)

1. **[B] `BC1-B3` aceito e fechado pela opção (a) estrutural (`PD2-SYNC-DIRTY` e `PD2-CARRY`):**
   - Em `SamplesStreamer` (`src/video_core/renderer_vulkan/vk_query_cache.cpp`): contador `std::atomic<std::uint64_t> unbudgeted_ledger_mutations{0};` e helper `NoteUnbudgetedMutation()` que executa `if (VideoCommon::RenderPages::playing_packet == 0) { unbudgeted_ledger_mutations.fetch_add(1, std::memory_order_relaxed); }`.
   - Chamado em **todas** as mutações do `ledger` em `SamplesStreamer` (verificado em `vk_query_cache.cpp`): `ledger.Begin(...)` (`:289`), `ResetTail` quando `ResetOutcome::Zeroed` (`:324`, que chama `ledger.AddZeroing()`) e `ledger.Reset()` (`:335`), `ledger.AddReport(...)` (`:367`) e `ledger.Seal()` em `CheckpointFor` (`:492`, cobrindo `PrepareCounter`, `WriteCounter`, `ResetCounter`, `Presync` e selo de banco). Em pacote postado (`playing_packet != 0`), é no-op em 1 ramo (o ganho do `BC1-TRAP-3` fica intacto).
   - `SamplesStreamer` e `QueryCacheRuntime` expõem `UnbudgetedLedgerMutations()` (1 `load(relaxed)`, sem `Retire` nem regiões); `SamplesPressure` carrega `std::uint64_t unbudgeted_mutations{};` preenchido em `Pressure(...)`.
   - Em `SamplesPostBudget` (`render_view.h`): `RefreshIfNeeded(bool caught_up, std::uint64_t unbudgeted_mutations, Pressure&& pressure)` reancora (`Refresh(pressure(true))`) quando `valid && (needs_refresh || unbudgeted_mutations != room.unbudgeted_mutations)` e `caught_up == true` (e se `!caught_up` com `unbudgeted_mutations != room.unbudgeted_mutations`, levanta `needs_refresh = true` para recusar conservadoramente até o próximo `caught_up`). Isso cobre automaticamente a Frente (`DmaPusher → SignalFence → Presync`), as drenagens de `GateOnEngine`/`GuardStreamWrite`, cercas aninhadas em `DrainCarriedOnEngine()`, corpos emprestados e qualquer mutação futura fora de pacote postado, sem lista manual de `MarkCaughtUp`.
   - **Teste diferencial + mutante obrigatórios (`src/tests/video_core/render_view.cpp`):** estender o diferencial de 40 seeds × 3.000 ops para **injetar mutações estrangeiras** no `Ledger` (selo de `Presync`, `AddReport` no `E`, `Reset` emprestado, `Begin` emprestado) entre as operações postadas, verificando `drains == 0` e `InFlight() < MaxPackets`; o mutante que remove a checagem `unbudgeted_mutations != room.unbudgeted_mutations` tem de falhar.
2. **[D] `BC1-D7` (`PD2-CARRY`):** **aceito.** No ramo `!OnLender()` de `CatchUpRender` (`vk_rasterizer.cpp:1308`), além de `WaitForAllPosted()`, executar a mesma guarda/espera de `has_pending_carried` de `WaitForRenderAtDrain` (com contagem em `front_catch_ups`), para que nenhuma entrada da Frente sem dreno passe com report carregado pendente.
3. **[D] `BC1-D8` (`PD2-SYNC-DIRTY`):** **aceito.** Documentado no contrato: com `BC1-TRAP-4`, `room.slices` deixa de ser estritamente decrescente; a previsão de `Discard`/`AlreadyZero` é exata porque `room.tail_has_report` é superconjunto estrito do real enquanto a reancoragem por `unbudgeted_mutations` (`BC1-B3`) valer; e zerar `room.last_is_zeroing = false` em `TryReserveQuery` é conservador (pois `Ledger::AddReport` não altera `last_is_zeroing`), afirmado em caso de teste em `render_view.cpp`.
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

### 32.84 Relato: delta do Bloco Crítico 1 (codador, 2026-11-21; `bbcd995..c61e87b0`)

```text
Item: BC1-B4, BC1-B5, BC1-D11 e BC1-D12. Commits: `2c320df8` e `c61e87b0` (2 de código). Relato: `draw-path-plan.md` 32.84.
Harnesses: FrameStats O2, TSan e ASan/UBSan: 472 casos e 1.293.278 asserções por build. BackStats: 38/1.104 em O2 e ASan/UBSan, três ordens. Asserções de tempo e taxa oscilaram no ASan/UBSan e passaram na repetição. Query Segments: 36/1.412.666 e progresso 13/96 em três ordens. Command lists O2 em três ordens: receita 20/243, integração 15/151 e fences idle 2/24.
Mutações: 47/47 derrubadas por asserção (12 render-pages, 27 render-view, 4 halt, 4 command lists). Controles: 0 falhas em 60, 60, 3 e 37 casos.
msvc-check sobre 81d1568: 9/9 arquivos, 0 achados. docs_check (--check e --commits) e code_index (--check): 0 problemas.
Não compilou na nuvem: build completo do emulador. Rasterizador Vulkan conferido por sintaxe.
Só o Windows confirma: build e A/B na sacada (imagem, cauda, E + Park e CarriedOnly <500/s).
Custo esperado: loads acquire nos pontos de entrada, espera e execução de pacotes, com uma publicação de pendência por fila e sem o incremento extra de epoch no ramo genérico. Falta o A/B.
Lacunas locais decididas: cortes sobre GpuSplit e DmaPusher no harness de command lists. Fixture do Kepler atualizado para usar os helpers reais de QMD.
Parei por: fim da entrega.
```

### 32.85 Parecer do delta do Bloco Crítico 1 (32.84) sobre `81d1568..c61e87b0` (revisor, 2026-11-21)

**Veredito** — lote bloqueado. [B] aberto — `BC1-B5`. `BC1-B4` fechado.

- **`BC1-B4` fechado (`2c320df8`).** O ID de instância entra tanto no memo de faixas quanto no atalho da chave
  de alvos. O teste troca a identidade na mesma geração e mantém o hit após a primeira marcação do novo espaço
  (`render_pages.h:178–224`, `vk_rasterizer.cpp:578–679`). O endereço reciclado deixa de ser uma identidade.
- **[B] `BC1-B5` segue aberto na leitura de macro.** O delta interrompe o restante do pacote e retira os
  seguintes sem executar seus corpos. Também propaga o halt pelo dreno, pelos cortes e pelas esperas cobertas.
  Em E, `Maxwell3D::ReadMacroMemory` arma `MacroQueryReadScope` e lê via `ReadBlock`
  (`maxwell_3d.cpp:367–375`). `FlushRegion` retorna cedo no `StaleHit`, antes de `CatchUpRender`,
  que é onde a checagem do halt está (`vk_rasterizer.cpp:3147–3177`, `:1399–1420`).
  `MemoryManager::ReadBlockImpl` então copia a palavra do report da memória do jogo
  (`memory_manager.cpp:488–508`). Um carry de report aceito marca a página antes de tocar
  (`vk_rasterizer.cpp:2261–2275`), portanto um carry que falhou em R pode deixar a página elegível para essa
  leitura. O modo relaxado admite atraso em execução normal. O estado terminal precisa impedir o consumo.
  Fecha com a checagem antes do retorno rápido, ou com uma fronteira comum que impeça esse consumidor de
  chegar à leitura depois de publicado o halt. Injetar falha com a política `macro_query_reads=stale` ativa
  e um report marcado elegível. Conferir que a leitura aborta antes da cópia, e que sem halt o caminho
  mantém zero novas esperas. O teste atual de dreno não passa por `FlushRegion`.
- **`BC1-D11` e `BC1-D12` atendidos no diff.** `StoreConsumed` acorda a espera por espaço sem pedir carry
  e registra os pacotes avulsos por motivo. `CarryOp` só publica pendência na transição e o ramo genérico
  de `CallMultiMethod` deixa o incremento por método a cargo de `CallMethod`
  (`gpu_split.cpp:248–304`, `vk_rasterizer.cpp:2012–2075`, `maxwell_3d.cpp:660–711`). Preservar os caminhos
  sem espera conforme o estudo 7 e o A/B de 32.83. A taxa de `CarriedOnly` e o total de trabalho de E mais
  `Park` ainda dependem da medição na sacada.

**Rodou** — leitura dos dois commits e dos testes. Sonda C++ do predicado de produção: com halt publicado,
`DecideMacroQueryRead` ainda devolve `StaleHit`; `ThrowIfFatalHalt` lança quando chamado. A sonda não executa
Vulkan. **Não rodou** — harnesses, mutantes e `msvc-check` já relatados em 32.84. Windows e A/B pendentes.

### 32.86 Relato: halt na leitura de report pela macro (codador, 2026-11-21; `e5f4847..53a880fd`)

```text
Item: BC1-B5 (micro-delta). Commit: `53a880fd`. Relato: `draw-path-plan.md` 32.86.
Harnesses: FrameStats O2, TSan e ASan/UBSan: 473 casos e 1.293.288 asserções por build. O primeiro O2 oscilou em render_thread.cpp:1042 e passou com o mesmo binário e seed.
Mutações: 18/18 de macro_query_reads derrubadas por asserção. Controle: 0 falhas em 61 casos. O mutante sem a guarda de halt falhou em dois casos.
msvc-check sobre acfaf46: 3/3 arquivos, 0 achados. docs_check (--check e --commits) e code_index (--check): 0 problemas.
Não compilou na nuvem: build completo do emulador. Rasterizador Vulkan conferido por sintaxe.
Só o Windows confirma: build, reprodução em jogo e A/B na sacada de 32.83.
Custo esperado: dois loads acquire no hit elegível com stale ativo, um no predicado e outro no retorno, com zero novas esperas. Falta medir em jogo.
Lacunas locais decididas: o teste modela a borda flush → cópia com os helpers reais. A sonda C++ extraiu o trecho de produção de FlushRegion e verificou os três cenários com colaboradores de teste. O mutante da sonda sem a checagem final falhou na asserção do halt tardio.
Parei por: fim da entrega.
```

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
