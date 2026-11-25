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
| SP | pipeline sem parada global e Trás mais leve | **`native_read_back=trap-early` com `idle`: 35,0 ms com o brilho certo, contra 42,2 do controle na mesma sessão (32.190).** A trás satura (90%). Próximo: apagar os descartados; promover a base nova (segunda partida, FE, Bananza, Pokopia, revisão); depois os lotes de trabalho da trás | 32.184 a 32.190; `critical-path-study.md` 8 |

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

### 32.188 Baixas adiantadas da leitura de volta (`native_read_back=trap-early`): a cópia sai logo depois da escrita (codador, 2026-11-25; sobre `0495fc35`)

Experimento (`AGENTS.md` 4.1), **entregue, desligado por padrão**; `fence`, `trap`, `trap-own` e `trap-async` sem
mudança de comportamento. Pedido: 32.187 (a cópia da leitura do `nrta` entra atrás do quadro e espera 3,9 a 4,3 ms).

- **O que a referência faz (`xLichx` `1d471c6`):** `BufferCache::RecordEarlyDownloads` grava, depois de cada dispatch e
  no `TickFrame`, cópias das páginas que aprendeu serem lidas depois de escritas (`read_back_pages`, duas leituras
  seguidas, até 512 páginas), como `ReadDownload` sem leitor (`QueueForHostRead`), com teto de 8 MiB por quadro e 512
  em voo; `NoteWorkRecorded` pousa as prontas; a leitura do jogo coberta por baixas em voo pula a operação de
  sincronia (`in_flight`, só `FinishRead`), e `DownloadLanding`/`PendingCpuWriteRanges` seguram as escritas da CPU até
  o pouso; `EDEN_NX2_READ_CHECK` refaz 1 em n baixas de forma síncrona e compara.
- **O que entrou aqui (`trap-early`):** como `trap-async`, e:
  - **Escrita da GPU (`QueueDownload`, sob a trava do cache):** a parte sobre `cpu_read_ranges` vai a `early_pending`
    (as páginas que o jogo leu, como o pedido; não a heurística de páginas aprendidas da referência).
  - **Trás, com a render alcançada:** `BufferCache::RecordEarlyDownloads` coleta `early_pending` como a leitura
    (`CollectReadCopiesKept`, sem os bytes que uma baixa em voo ainda traz fresca, `ReadDownloads::Queue::ForEachFresh`)
    e grava uma entrada `early` na fila de `trap-async` (`RecordReadDownload`, staging adiada, tick aberto, sem `Flush`).
    Dois ganchos, em `vk_rasterizer.cpp`: o `SCOPE_EXIT` de `RasterizerVulkan::DispatchCompute` (depois de
    `FlushStorageWrites` e das cópias de lista, sob as duas travas) e `RasterizerVulkan::TickFrame` (antes do
    `BufferCache::TickFrame`); cada um dá `scheduler.Flush()` depois de soltar as travas (PD2-E4-B2), para a cópia não
    esperar o trabalho do quadro seguinte.
  - **Render thread:** nada novo e **nenhum catch-up a mais**: os dois ganchos já começam com `CatchUpRender`
    (`DispatchCompute`, `Submit` no `TickFrame`) e a trás não posta nada entre ele e a gravação; toda escrita anotada
    já está gravada antes da cópia. Custo por quadro: um `Flush` a mais no `TickFrame` e um por dispatch que gravou
    cópia adiantada (contados na linha como entradas/s).
  - **Pouso:** quem acha a baixa pronta (`BufferCacheRuntime::HostReadDoneTick`, o contador do semáforo, sem o teto
    da render) pousa tudo até ali, da mais velha à mais nova (`LandDoneReadDownloads`): a trás no `TickFrame`, a thread
    do jogo na leitura armada (`ReadTrapFlushArea`, antes de decidir a área) e a operação de sincronia de uma leitura
    (`DownloadMemoryForRead`). Os bytes pousados saem de `gpu_modified_ranges` e entram em `early_landed`.
  - **Leitura do jogo:** (a) os bytes já pousados: a área sai preemptiva e **não há operação de sincronia** (contada
    como pousada na leitura ou antes); (b) em voo: a operação de sincronia segue (as escritas da CPU seguradas são
    aplicadas antes, como em `trap-async`), não copia o que a entrada traz fresco e devolve o tick dela; a thread do
    jogo espera só esse tick (submetido; se não estivesse, a operação submete e conta); (c) o resto copia como
    `trap-async` (contado como perdida).
- **Cópia adiantada velha:** escrita da GPU depois da cópia (`QueueDownload` → `ReadDownloads::Queue::GpuRewrote`): a
  entrada ainda pousa o valor da hora da cópia, mas os bytes ficam modificados pela GPU e armados; a leitura seguinte
  arma, acha-os modificados e baixa de novo (não são "frescos"). `early_landed` também os perde.
- **Escritas da CPU entre a cópia e o pouso:** aplicadas (`WriteMemory`, `ClearDownload`): `ReadDownloads::Queue::Replaced`
  tira os bytes do pouso, como em `trap-async`. **Resíduo declarado, maior que o de `trap-async`:** escrita da CPU
  segurada e ainda não aplicada quando a entrada pousa é sobrescrita pela cópia (o pouso fora da operação de
  sincronia não aplica as seguradas antes); a janela vai da cópia (fim do dispatch ou do quadro) ao pouso, a mesma
  classe da cópia dos fences do padrão (`PopAsyncBuffers`). A referência fecha isso com `DownloadLanding`; não
  portado (caminho de escrita dos núcleos). Por isso o caso (b) não pula a operação de sincronia como a referência.
- **Staging:** `ReadDownloads::EarlyBudget`: até **8 MiB por quadro** de cópias adiantadas e **64 entradas em voo**
  (adiantadas ou de leitura); além disso o lote cai inteiro (contado em MiB/s), os bytes seguem modificados e armados
  e a leitura baixa como `trap-async`. As entradas pousam no máximo no `TickFrame` seguinte ao fim da GPU; a staging vai
  ao anel de morte. Marca d'água por janela na linha.
- **`trap-early-check`:** como `trap-early`; a leitura que acha bytes pousados por cópia adiantada não sai preemptiva e
  a operação de sincronia (`CheckEarlyLanded`) espera as entradas sobre a área, pousa, copia os mesmos bytes do buffer
  agora com `Finish` e compara com a memória do jogo; diferença vira contador na linha e `LOG_ERROR` `[ReadBack]`
  (16 linhas, depois potências de dois). Lento: só para conferir. Falso positivo possível (hipótese): escrita da GPU que
  não passa por `QueueDownload` nem `ClearDownload` (resultado de query escrito no buffer).
- **Contadores:** linha `Read back early (native_read_back=...)` (`storage`, `medium`, só nos dois modos): cópias
  adiantadas/s e MiB/s, caídas pelo teto, MiB/s pousados; leituras servidas por bytes pousados na leitura, antes, por
  cópia adiantada em voo, por baixa de outra leitura em voo, perdidas, ticks submetidos pela leitura; staging em voo
  (marca d'água, MiB e entradas); conferidas/s, MiB/s e diferenças. A espera da thread do jogo segue na linha
  `Read back wait` (só as leituras que passam pela operação; as do caso (a) não entram nela).
- **Diferenças da referência e por quê:** páginas por `cpu_read_ranges` (pedido; sem heurística nova); sem pular a
  operação no caso (b) (sem `DownloadLanding`); pouso só no `TickFrame`, na leitura e na operação, não a cada 32 draws
  (menos consultas ao semáforo; a cópia de um draw só sai no fim do quadro); teto de entradas 64, não 512 (a fila é
  varrida por leitura); a conferência compara os bytes pousados com uma baixa síncrona na leitura que eles servem (a
  referência sorteia 1 em n baixas e compara cópia com cópia).

```text
Item: 32.188 (baixas adiantadas). Commits: `0495fc35..HEAD`. Estado: entregue, `trap-early` e `trap-early-check` desligados.
Harnesses: policy-harness: 146 casos / 3.514 asserções, -O2 e ASan+UBSan, ordem declarada e sementes, mais os processos
  isolados; gpu-written-lists-harness: 101 casos e 22 de ganchos (`WriteMemory`, `CachedWriteMemory` extraídos),
  seis rodadas cada; back-stats-harness: 47 casos / 1.280 asserções, três builds e ordens.
Mutações: 10 de 10 derrubadas (3 `nrb-*`, 7 `rdl-*` novas); 2 reescritas por não compilarem sob `-Werror`;
  controles do executor 10 de 10.
msvc-check: 12 arquivos, 12 conferidos, 0 achados; um `static_assert` plantado em `CheckEarlyLanded` foi pego pela
  instância de `vk_rasterizer.cpp`.
Não compilou na nuvem: `buffer_cache.h` (templates), `vk_rasterizer.cpp`, `vk_buffer_cache.cpp`, `gpu.cpp`,
  `back_thread_stats.cpp` (só o msvc-check e os harnesses que os incluem ou extraem). De passagem: o substituto de
  `BackStats` do gpu-written-lists-harness não tinha `read_host_ticks` (32.186) e o harness falhava; corrigido à parte.
Só o Windows confirma: o quadro e o brilho; leituras servidas por pousadas contra perdidas; a espera por leitura.
Custo esperado: desligado, um teste de `bool` em `QueueDownload`, `WriteMemory`, `CachedWriteMemory`, `ClearDownload`,
  `TickFrame`, `ReadTrapFlushArea` e no fim de cada dispatch. Ligado: um `Flush` por quadro e por dispatch com cópia.
Lacunas locais decididas: acima (páginas por `cpu_read_ranges`, caso (b) pela operação, teto 8 MiB e 64 entradas).
Parei por: fim da entrega.
```

- **Rodada do Windows (uma `medio` por braço, mesma sessão):** `combo-sl qmdi` (controle), `pin combo ind sl134 qmdi
  idle nrta` e `pin combo ind sl134 qmdi idle nrte`. Decidem: o quadro e o brilho; na linha `Read back early`, leituras
  servidas por bytes pousados (na leitura ou antes) contra em voo e perdidas, MiB/s copiados e caídos pelo teto; na
  `Read back wait`, leituras que passam pela operação por segundo e a GPU do host por leitura. Se o brilho quebrar,
  uma partida `nrtec` e a linha das diferenças.

### 32.189 Rodada do Windows de 32.188: `nrte` 35,0 ms com o brilho certo, `nrta` 37,9, controle 42,2 (testador, 2026-11-25; build `c67ddfb8`, `Release`; logs `933516a`)

Uma `medio` por braço, na mesma sessão, Ocarina embaixo da sacada, pelo DS-2 (`run -DebugServer`, `run_route.py`
com `routes/ocarina-under-balcony.json` sem ajuste nos três braços, `quit`). Janela de 30 s da cena: de 5 a 35 s depois
do `wait_stable` (`perf_report --from/--to`: controle 77..107 s do log, os outros 71..101). Linhas de leitura: média
das 7 ou 8 linhas da janela. Brilho a olho no `screenshot` do passo 9: certo nos três, então sem `nrtec` e sem print.

| Braço | Quadro | `1% low` | `>40 ms/min` | Draws/quadro | `Finish` da trás |
| --- | --- | --- | --- | --- | --- |
| `combo-sl qmdi` (controle) | 42,2 ms (23,7 FPS) | 19,9 | 1212 | 20 | 0,5/s |
| `pin combo ind sl134 qmdi idle nrta` | 37,9 ms (26,4) | 21,0 | 294 | 23 | 0,3/s |
| `pin combo ind sl134 qmdi idle nrte` | 35,0 ms (28,6) | 22,6 | 34 | 25 | 0/s |

- **`Read back` (`outside the address space`):** 0/s nos dois. Leituras do jogo que esperaram: `nrta` 118/s, 5,8 ms
  cada (678 ms/s); `nrte` 55,5/s, 2,9 ms cada (163 ms/s). Downloads em cercas: 0/s nos dois.
- **`Read back wait`, por leitura que esperou:** `nrta` fila 1,41 ms, operação 0,04, GPU do host 4,31; 117 downloads/s,
  0 `Finish`, 5,2 cópias cada, 118/s servidas em voo. `nrte` fila 1,98 ms, operação 0,08, GPU do host 0,87; 55,5/s
  pela operação, downloads para leitura 20,4/s, 0 `Finish`, 0,39 cópias cada, 39/s servidas em voo.
- **`Read back early` (`nrte`):** cópias adiantadas 1.860/s, 66,7 MiB/s, caídas pelo teto 0/s (0 MiB/s), pousadas
  66,7 MiB/s; leituras servidas por bytes pousados na leitura 5,6/s, antes 1.720/s; por cópia adiantada em voo 33,9/s,
  por download anterior em voo 0,13/s; perdidas (cópia própria) 0,38/s. Pico de staging em voo 2,35 MiB em 57 entradas.
- **Ressalvas:** draws por quadro diferem entre braços (20, 23, 25), como na rodada de 32.186. O controle desta sessão
  (42,2) está acima do de 32.183 (40,0, outra sessão). Uma partida por braço: o ruído entre partidas não foi medido.
  Não há teto `idle` nesta sessão; comparar com o 32,3 de 32.186 é de grau baixo.

### 32.190 Leitura de 32.189: `trap-early` tira 7 ms com o brilho certo e deixa a trás saturada; a próxima espera é trabalho dela (planejador, 2026-11-25; logs `933516a`, guardados em `docs/logs/2026-11-25-nrte-c67ddfb/`)

- **Medido, mesma sessão, uma `medio` por braço:** controle 42,2 ms, `nrta` 37,9, `nrte` 35,0, brilho certo nos três;
  `>40 ms/min` cai de 1.212 para 34. **−7,2 ms (17%) contra o controle.** Uma partida por braço: o ruído entre partidas
  desta cena não foi medido (na sacada era ~3 ms, 32.176).
- **A trás satura no `nrte`:** 27,8 ms de trabalho + 3,2 de giro em 34,5 ms de quadro (90% na CPU; controle 73%). As
  leituras do jogo ainda esperam 163 ms/s (55/s × 2,9 ms), agora sobretudo **fila da trás** (1,98 ms de 2,9). Com a trás
  cheia, o próximo ganho é trabalho dela (os lotes de 32.171 e de 32.184), não mais espera.
- **Base nova de medida:** `pin combo ind sl134 qmdi idle nrte`. Para virar padrão (`AGENTS.md` 4.1, promoção): segunda
  partida de cada braço, FE, Bananza e Pokopia sem regressão nem imagem errada, revisão do diff de 32.182, 32.186 e 32.188
  e desenho curto. Até lá fica em perfil.
- **Apagar agora** (sem ganho medido): `deliver`, `deliver-queries`, `report_fences`, `list_draw_on_back`, o BAL e o modo
  `trap-own` (52,8 ms, 32.187).
- **Ferramenta:** o erro do `quit` no Windows (`debug-server.md` 4.7) era a sonda: a conexão a porta fechada em localhost
  estoura os 2 s antes da recusa. Corrigido: o timeout da sonda conta como "não escuta".

### 32.191 Retirada dos experimentos sem ganho de 32.190 (codador, 2026-11-25; sobre `9e93d5c0`)

O que 32.190 mandou apagar saiu do código, um commit por item; o resto ficou igual. Medidas no Ocarina, Windows,
uma partida por braço (ruído entre partidas não medido).

| Item | Medida que o derrubou | Commit | O que saiu |
| --- | --- | --- | --- |
| `native_acquire_fences=deliver` e `deliver-queries` (32.177) | 40,0 e 38,5 ms (`dlv`), 40,0 (`dlvq`) contra 38,5 do controle; força como o `quiet` (32.181) | `b726d4c0` | os dois modos, a divisão do `FenceWork` por cache (`committed_downloads` e afins, `HasCommittedAsyncFlushes`), as decisões na linha `Acquire fence waits (D5)`, testes, mutantes, perfis `dlv` e `dlvq` |
| `report_fences=batched` e `posted` (32.175) | 40,0 ms nos dois; 1,5 release por fence (32.181) | `e77a85cb` | a política, `SignalFenceBatched`/`FlushBatched`, o report com fence postado na render e o escopo de publicação dele (`CarriedOp` volta a 32 bytes, teste BC1-D5 a 264), a linha `Release fences`, testes, perfis `rfb` e `rfp` |
| `list_draw_on_back=owner` e `reads` (32.180) | 47,6 a 50,0 ms; 787 draws/s de mesh leem o slot de volta (32.181) | `655970aa` | a política, `OwnedByBack`, o veto de `PrepareCall`, os contadores na linha `Indirect lists (SL-5)`, testes, perfis `ldo` e `ldr`; sob `macro_on_back` a chamada volta a cair no corte (`FallBack::MacroOnBack`) |
| BAL: tabela de rotas e as doze políticas `route_*` (32.160, de volta em 32.180) | `... dlv bal` 38,5 ms, igual ao controle (32.181) | `a7e8ae38` | o mesmo que `e7d2a88e` tirou: `render_route.h`, a linha `Routes (BAL)`, testes, sítios de estatística, perfis `bal` e `combo-bal` |
| `native_read_back=trap-own` (32.186 b) | 52,8 ms, o pior dos três; ~8x mais leituras, cada uma com um `Finish` (32.187) | `2b5a8114` | o modo e o perfil `nrto`; os modos seguintes descem um índice |

- **Ficou de propósito:** `native_acquire_fences` `idle`, `force` e `quiet` (o `quiet` lê `FenceWork` sem os campos
  apagados); `native_read_back` `fence`, `trap`, `trap-async`, `trap-early`, `trap-early-check`, e a correção de
  `55408626` (a leitura fora de canal nativo esquece as armadilhas da área), que o `trap` também precisa.
- **Registro:** `kEntries` cai de 58 para 44 políticas; `native_read_back` é a última (índice 43).

### 32.192 Próximo: o trabalho da trás, começando pela entrega do draw à render (planejador, 2026-11-25; sobre a proposta da Neon e o plano de 32.184)

- **Por quê agora:** com `nrte` a trás está a 90% (32.190); o que se cortar dela deve virar quadro.
- **Primeiro experimento (codador):** a entrega do draw à render numa passada só. No perfil de 32.171 (registro) a trás
  gasta ~3,4 ms por quadro em `GraphicsPipeline::CaptureHandles` (1,35), `RasterizerVulkan::RenderViewState::Fill`
  (1,32) e o próprio `TryPostDraw` (0,72), contra ~1 ms no Fritchii v6.2; a busca do pipeline, 0,6. Alvo, hipótese:
  −2 ms de trabalho da trás. Política desligada, contador, modo no log (`AGENTS.md` 4.1).
- **Segundo, depois do primeiro medido:** o upload inline e as queries e reports postados na render (alcances da render
  pela trás: 3.512/s com `nrte`), que toca o dono da escrita e a ordem com o compute que lê; e as baixas adiantadas por
  página aprendida (com `nrte`, 77 MiB/s de cópias adiantadas e 2.446 submits/s contra 1.140 no controle).
- **Não entra pela evidência que se tem:** proteção seletiva sob `use_reactive_flushing` para cortar as travas `other`.
  Com `nrte` elas são 215 ms/s contra 88 no controle, mas o teto `idle` sem armadilhas já dava 267 (32.185): o aumento
  acompanha o ritmo do `idle`, não as armadilhas.
- **Um implementador por vez nestes arquivos:** a Neon pode revisar o desenho e o diff; o código sai pelo codador.

### 32.193 Relato: a entrega do draw à render sem a varredura dos bindings (`draw_handoff=lean`) (codador, 2026-11-25; `1b1a8a81..41016782`)

Experimento (`AGENTS.md` 4.1), **entregue, desligado por padrão** (`walk`); pedido de 32.192. Política, modos e linha:
`env-switches.md`; perfis `dhl` e `dhv`.

```text
Item: 32.192, primeiro experimento. Commits: `1b1a8a81..41016782` (5 commits) e o deste relato. Relato: `draw-path-plan.md` 32.193.
Harnesses: policy-harness: 131 casos / 2.608 asserções, -O2 e ASan+UBSan, ordem declarada e sementes, mais os processos
  isolados; frame-stats-harness: 530 casos / 1.349.511 asserções, -O2, TSan e ASan+UBSan; back-stats-harness: 47 casos /
  1.273 asserções; pipeline-key-harness: 2 casos / 3.753 asserções; cq-harness: 7 casos / 48.055 e 3 casos / 54 asserções.
Mutações: 32 de 32 derrubadas por asserção (`draw-handoff-mutants.py`: 24 em `draw_handoff.h`, 8 em `HandleCapture::SameAs`);
  controle 0 de 9 casos `[draw-handoff]`.
msvc-check: `1b1a8a81`, 11 arquivos: 11 conferidos, 0 parciais, 0 achados.
Não compilou na nuvem: `vk_rasterizer.cpp`, `vk_graphics_pipeline.cpp`/`.h`, `maxwell_3d.cpp`, `back_thread_stats.cpp` (só a sintaxe do msvc-check).
Só o Windows confirma: o mecanismo inteiro, `verify` com 0 diferenças no Ocarina, a imagem e o ganho na trás.
Custo esperado: desligado, um teste de bool por pacote e por draw postado e um por `ProcessCBBind`; ligado, ver abaixo.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **O que a trás deixa de fazer por pacote (`lean`):** `RenderViewState::FillStages` não compara mais os **160**
  bindings (5 estágios × 32 bancos, não 90 como dizia 32.192) com os do último pacote; compara só os que
  `Maxwell3D::ProcessCBBind` escreveu desde o último (`Maxwell3D::cbuf_bind_notes`, `DrawHandoff::NotedChanges`), na
  mesma ordem, com o mesmo resultado. No XP-3 de 32.190 mudam ~2,5 bindings por pacote. E por draw postado,
  `GraphicsPipeline::CaptureHandles` pula os estágios sem descritor de textura ou imagem (`CaptureStages`, calculado no
  construtor), sem tocar o `Shader::Info` deles.
- **Fica igual (não é deste corte):** `Pack` (0,30 ms), o resto de `Fill` (`draw_state`, `engine_state`, flags), o
  próprio `TryPostDraw` (0,72) e a busca do pipeline (0,6, já com atalho em `PipelineCache::CurrentGraphicsPipeline`).
- **Estimativa, hipótese por leitura (perfil de 32.171, ~85 mil pacotes/s):** a varredura toca ~5 KiB por pacote; tirá-la
  deve render **0,4 a 0,8 ms por quadro** dos 1,32 de `Fill`; o pulo de estágios, **0,05 a 0,15** dos 1,35 de
  `CaptureHandles`. Total **~0,5 a 0,9 ms dos 3,4**, abaixo do alvo de −2 ms de 32.192. O resto dos 3,4 parece ser
  outra coisa (hipótese, a confirmar com a captura nova do `nrte`): o pacote mora num anel de 64 `PostedSlot` de
  >17 KiB cada (o `ViewUpdate` leva `words` de 14 KiB e `stages`), o anel anda cheio (marca d'água 63 de 64) e os campos
  escritos em todo pacote ficam espalhados por ele: cada pacote escreve linhas frias que a render leu da última vez.
  O pacote compacto da referência (spans de tamanho variável num anel de bytes, `one_follower.h`) é o próximo corte se a
  captura mostrar `Fill` e o próprio `TryPostDraw` em falta de cache.
- **`verify`:** os bindings são montados do jeito `lean` sobre uma cópia do que foi enviado e do jeito `walk` no pacote;
  compara a lista (contagem, ordem, estágio, banco e binding) e o estado enviado depois dos dois
  (`DrawHandoff::SameChanges`, `SameBindings`). A captura é feita do jeito `lean` num rascunho e do jeito `walk` no
  pacote; compara a resposta e o conteúdo (`HandleCapture::SameAs`: selo, palavras na ordem, blocos com bytes, registros).
  O pacote postado é sempre o de `walk`. Diferença: contador, alarme da linha e `LOG_ERROR` `[DrawHandoff]` (16 primeiras).
  **Interferência declarada:** a captura lê a memória duas vezes; escrita do jogo num constant buffer entre as leituras
  aparece como diferença.
- **Contadores** (linha `Draw hand-off (draw_handoff=...)`, `split`, `medium`, só fora de `walk`; os de `verify` contam
  em qualquer nível): draws postados pelo caminho novo/s, atualizações de view/s, bindings comparados por atualização (a
  varredura compara 160), bytes de estado de view carregados por atualização (pares ou palavras, flags movidos, bindings
  inteiros ou mudados, `draw_state` com os índices inline, hint e condição), estágios pulados por draw, quedas para a
  varredura por motivo (`stages whole`, `bound engine changed`, `not noted yet`, `bind outside the table`), pacotes
  comparados/s e diferenças (deve ser 0). Sem sítio novo de `BackStats::Enabled()`: `stats_sites.py` sem linha nova.
- **Lacunas decididas (desenho da promoção):** dono das notas: o motor ligado; escreve `ProcessCBBind` e lê e limpa
  `RenderViewState::Fill`, os dois na trás (o executor do motor; a varredura já lia `bound.state` ali sem trava).
  Verificado: `ProcessCBBind` é o único escritor de `Maxwell3D::state` (`maxwell_3d.cpp`, `ProcessCBBind`; o HLE de
  `macro.cpp` passa por ele). As notas só começam depois do primeiro pacote `lean` de cada motor (`note_cbuf_binds`);
  até lá, outro motor ligado, semente ou bind fora da tabela, o pacote vai pela varredura e a queda é contada.
  Lifetime: as notas vivem no motor; o motor de view não anota (nunca executa métodos).
- **O que derrubaria a regra:** um escritor de `state.shader_stages` fora de `ProcessCBBind` (o `verify` acusa) ou a
  execução de `ProcessCBBind` fora da trás com a render ligada.
- **Surpresa:** `render-view-mutants.py` já tem, na base `1b1a8a81`, 10 padrões que não acham o texto do
  `render_view.h` (`block-bytes-kept`, `compare-block-prefix`, `sites-line-wrong-name` e outros): a bateria inteira
  para no primeiro. Não mexi (fora do pedido); o `SameAs` não acrescenta nenhum.

**Rodada do Windows:** uma `medio` por braço, mesma sessão: `pin combo ind sl134 qmdi idle nrte` (controle) e
`pin combo ind sl134 qmdi idle nrte dhl`; mais uma `pin combo ind sl134 qmdi idle nrte dhv` (diferenças 0; o tempo dela não
conta). Ler: quadro, `Back thread` (trabalho e giro), a linha `Draw hand-off` (quedas, bindings por atualização), o brilho
e a imagem; e, se houver captura de CPU, `Fill`, `CaptureHandles` e o próprio `TryPostDraw` nos dois braços.
