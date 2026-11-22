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
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional (26.2); PD-2 E1–E3 `aprovado`; E4 `aprovado` (B8 fechado, 29.21); **E4e (`handle_tables`) `bloqueado` (PD2-E4e-B1, 31.2); E5 `aprovado` (B1 32.5; B3/B4' 32.9); AUD-B1/AUD-D1..D7 e Lote 4 `aprovado` (32.58, 32.59); Bloco Crítico 1: diff `aprovado` (32.87), Windows pendente; Bloco Crítico 2 `aprovado` (32.102), Windows pendente; Bloco Crítico 3: LW-2b e FM-1 `aprovado`, BC-U2 `aprovado` (32.113), Windows pendente; Bloco 4: TC-M1 `aprovado` (32.113), Windows pendente, QC-1 `bloqueado` (BC4-B5, 32.111)** | 24, 29 (registro), 31, 32 |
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

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)
### 32.88 Relato: Bloco Crítico 2 (codador, 2026-11-21; `605a7814..e5037e25`)

```text
Item: RT-M1 e PD2-WFI. Commits: `8c6d838f` e `e5037e25` (2 de código). Relato: `draw-path-plan.md` 32.88.
Harnesses: frame-stats 480 casos e 1.297.706 asserções em O2, TSan e ASan+UBSan. Após o ajuste das asserções, render-view recompilado nos três builds com 68 casos e 698.863 asserções. Repeti rodadas de O2 após oscilações de escalonamento em submit, idle publish e WaitForAllPosted.
Back-stats: 38 casos e 1.104 asserções por ordem em O2 e ASan+UBSan. Houve duas oscilações de taxa em ASan nas tentativas com GCC e Clang. As três ordens passaram com Clang após repetir a seed 12.
Query-segments: 36 casos e 1.412.666 asserções. Progresso: 13 casos e 96 asserções. Três ordens em O2, TSan e ASan+UBSan.
Command-list: 20/243 receita, 15/151 integração e 2/24 fences-idle (casos/asserções). Três ordens em O2, TSan e ASan+UBSan.
Mutações: 35 de 35 derrubadas por asserção. Render-view 31 de 31, controle 0 de 68. Retenção no ledger de samples 4 de 4, controle 0 de 36. RT-M1 isolado 7 de 7, controle 0 de 62.
msvc-check sobre 5e54ce3: 16 de 16 arquivos verificados, 0 achados. RT-M1 isolado: 6 de 6, 0 achados. docs_check (--check e --commits) e code_index (--check): 0 problemas.
Não compilou na nuvem: build completo do emulador. Os caminhos Vulkan foram conferidos por sintaxe.
Só o Windows confirma: A/B da sacada em 32.81, E + Park, imagem, cauda, taxa de pacotes e zero alarmes.
Custo esperado: validação do lookup no retorno ao legado e deduplicação no aceite de reports. A janela vazia pula a resolução em E e o pacote sem destinos ou junções evita a trava em R. A marcação das páginas como GpuModified ocorre em E (32.94/32.95). Falta medir.
Lacunas locais decididas: limite de 256 páginas distintas por janela, histórico de TFB entre canais até o WFI legado e estágios Task/Mesh na barreira quando a extensão está disponível. Rebase sobre 605a7814 com mudanças só de docs desde f79e495.
Parei por: fim da entrega.
```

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

### 32.97 Relato: Bloco Crítico 3 (codador, 2026-11-22; `86c48b76..36c4a504`)

```text
Item: LW-2b, FM-1 e BC-U2. Commits: `4850e0a7`, `3392ab8c`, `36c4a504` (3 de código). Relato: `draw-path-plan.md` 32.97.
Harnesses: frame-stats 487/1.347.100 (casos/asserções) em O2, TSan e ASan/UBSan. O caso concorrente usa MemoryTrackerBase e UniformKeepTable reais.
Command-list: 31/383 receita e cópias, 16/161 integração, 2/24 fences-idle (casos/asserções), três ordens em O2, TSan e ASan/UBSan. O TU isolado de FM-1 contou zero alocações nos três builds.
Outros harnesses: back-stats 38/1.104 em O2 e ASan/UBSan nas três ordens. Asserções de taxa em ASan oscilaram e passaram ao repetir o binário. GPU-written-lists 72/63.073.720 e hooks 16/451.768 em O2 e ASan/UBSan. Fences 9/42 e query-segments 36/1.412.666 + progresso 13/96 em O2, TSan e ASan/UBSan.
Mutações: 15 de 15 derrubadas por asserção. Controles sem falhas em 11 casos de cópias, 38 de command lists, 12 de uniformes e 108 de política.
msvc-check: sobre e5275aa3, 25 arquivos checados, 1 parcial, 0 achados. A fixture de fence_manager_deferred.cpp exige os stubs do harness, onde passou nos três builds. docs_check e code_index sem problemas.
Não compilou na nuvem: build completo, incluindo caminhos Vulkan, OpenGL e os templates do buffer cache.
Só o Windows confirma: imagem e A/B no Ocarina em 32.89/32.92. keep-verify primeiro na Base+pin e no Combo com WFI.
Custo esperado: LW-2b acrescenta 128 bytes de máscara por página e opera por palavra tocada. Os avisos de escrita elevam gerações de managers existentes também com keep desligado. A tabela ocupa cerca de 6,5 KiB no Vulkan x64, incluindo referências de stream e hashes. FM-1 não aloca o callback de DMA. O perfil 103726 mediu stage buffers em 7,4%, ~3,3 ms/quadro. Ganho do bloco ainda sem medida.
Lacunas locais decididas: os avisos de escrita cobrem as subfaixas mapeadas de DMA/texturas e os downloads assíncronos do buffer cache. KeepVerify usa CityHash64 em RAM. Os testes de memória usam rastreador e slots reais com escritores simulados, exceto CachedWriteMemory, exercitado pelo corpo extraído. O teste 1-shot executa FrontCallMultiMethod, FrontRunMacro, FrontRunOnBack e a thunk extraídos, com receptores de teste no back e no dry run. Base 86c48b76 só acrescentou docs sobre e5275aa3.
Parei por: fim da entrega.
```

### 32.98 Parecer do diff do Bloco Crítico 2 (`8c6d838f`, `e5037e25`; relato 32.88) (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: BC2-B6. O `RT-M1` está aprovado. No `PD2-WFI`, só a operação de obtenção diverge.

- **`RT-M1`, aprovado.** A classificação em duas etapas confere: o Mesh com quads ou com índices de 8 bits só vai ao
  legado depois que o pipeline é resolvido, e o reset indireto pula o Mesh. `slot.params` só é escrito para vértice, e
  ninguém o lê para Mesh (`vk_rasterizer.cpp:1888–1891,2436`). O reuso do lookup (BC2-D2) cai quando qualquer um destes
  muda: `view_epoch`, `CommandMapGeneration`, `squashed_blend`, `GraphicsStagesUnchanged` (com relida do cabeçalho de
  Mesh) e `InvalidationGeneration`, que sobe em `InvalidatePageEntries`. A indicação de build adiado continua sendo da
  busca que serviu o draw (`TakeDeferredDraw` só quando não reusa).
- **[B] BC2-B6 (`PD2-WFI`, posse de GPU sobre páginas inteiras):** E obtém os destinos com
  `ObtainBufferOperation::MarkAsWritten` sobre faixas de 4 KiB (`vk_rasterizer.cpp:3951–3956`). O legado obtém as mesmas
  páginas com `DoNothing` (`vk_query_cache.cpp:1787`). `MarkWrittenBuffer` (`buffer_cache.h:487`) faz quatro coisas:
  - marca a página inteira como `GpuModified` e arma `QuietPages`;
  - põe a página em `QueueDownload`, que devolve a página inteira à memória do jogo no fence;
  - leva a página ao registro de escritas da GPU (`NoteGpuWrite`), que muda o dreno das leituras de memória de macro (MD)
    e o das listas;
  - conta uma mutação `Draw`/`ProducerCopy` de LW-2.

  Isso a cada WFI (~1.700/s), sobre as páginas de report, onde o jogo também escreve e lê pela CPU. O download pode
  devolver à memória do jogo um valor de report antigo da cópia na GPU, por cima da escrita do cache de queries. O
  desenho fechado do Bloco 2 não previa essa troca, que nasceu da minha deixa BC3-D11/BC3-D16 (retirada abaixo). Fecha
  quando: a obtenção volta a `DoNothing`, com o `MarkUsage` mantido, e um teste prova que o WFI postado deixa
  `gpu_modified_ranges` e o registro de escritas da GPU como o legado deixa para as mesmas páginas, com um mutante que
  reponha `MarkAsWritten`.
- **Retirada (BC3-D11 em 32.91 e BC3-D16 em 32.93):** a premissa de que "o caminho rápido de hoje só fica certo se E
  marcar `GpuModified`" caiu. O legado nunca marca (`vk_query_cache.cpp:1787`). O valor chega à memória do jogo pela
  escrita do cache de queries (`query_cache.h:328–337`, com `InvalidateRegion`, que sobe a geração). Com `DoNothing`, o
  WFI postado tem a mesma visão do legado para o caminho rápido e para o `BC-U2`. Sai do desenho do Bloco 3 o item
  "Interação com `PD2-WFI`" de 32.92 (3) e 32.94 (3). O `keep-verify` no Combo com o WFI postado continua.
- **Conferido sem achado:** a ordem em R (carry → replay → sync só de samples → barreira → `played.Done()`). A falha
  pela trava publica o halt, descarta os comandos destacados e relança. O `AccumulateFlushes` sob a trava equivale ao
  `SignalOrdering` (Vulkan tem `HAS_ASYNC_CHECK`). A retenção pula o mutex com o atômico vazio, e as junções só são
  carimbadas pelo pacote que as fez. O TFB fica isolado (recusa e `PostedWfiScope` no `EndRenderPass`). As três lacunas
  locais são aceitas: acima de 256 páginas, a recusa vai ao legado e é contada; o histórico de TFB se limpa no primeiro
  WFI legado; os estágios de Task/Mesh só entram com as duas features (`vulkan_device.cpp:1528`).
- **[D] BC2-D3:** o `SyncValues` postado desreferencia `FindWfiSyncTarget` sem testar nulo
  (`vk_query_cache.cpp:1725`). Hoje o `RequireWfiTarget` impede isso, mas a garantia está em outra função. Alternativa:
  testar nulo ali e publicar o halt.

**Rodou:** só leitura dos dois commits contra 32.72–32.82 e o código citado. Não repeti as suítes nem os mutantes de
32.88. **Não rodou:** build completo, jogo e A/B (Windows).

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

### 32.100 Fechamento dos pareceres `32.98` (`BC2-B6`, `BC2-D3`) e `32.99` (`BC4-D1`..`D4`) (planejador, 2026-11-22; sobre `fcb0865`)

- **Bloco Crítico 2 (`32.98` — `RT-M1` aprovado; `PD2-WFI` micro-delta de 1 commit):**
  - **`BC2-B6` (aceito):** em `RasterizerVulkan::TryPostWaitForIdle` (`vk_rasterizer.cpp:3951–3956`), voltar `ObtainCPUBuffer` para `ObtainBufferOperation::DoNothing` (mantendo `buffer->MarkUsage(offset, end - first)`), idêntico ao legado (`vk_query_cache.cpp:1787`). Incluir teste provando que o WFI postado deixa `gpu_modified_ranges` e o registro de escritas da GPU iguais ao legado para as mesmas páginas, + mutante que reponha `MarkAsWritten`.
  - **`BC2-D3` (aceito):** em `QueryCacheRuntime::SyncValues` postado (`vk_query_cache.cpp:1725`), testar `target == nullptr` antes de desreferenciar, publicando `RenderThread::PublishFatalHalt()` + `LOG_ERROR` (defesa local, sem depender só de `RequireWfiTarget`).
  - **Retirada registrada (`BC3-D11`/`BC3-D16`):** removida a premissa de marcação `GpuModified` em `E` no WFI (`32.92` item 3 e `32.94` item 3); `keep-verify` no Combo com WFI postado segue mantido.
- **Bloco Crítico 4 (`32.96` + `32.99` — desenho fechado, pronto para a fila do codador):**
  - **`BC4-D1` (aceito):** A/B do Bloco 4 julga ganho em tempo de quadro e cauda na **Base+`pin`** (onde `QC-1` e `TC-M1` rodam em `E`); no Combo, exige **sem regressão** (até `E` cair ao nível de `R`). O "Pare se" combina Base+`pin` com o perfil de `R`.
  - **`BC4-D2` (aceito):** em `HandleTableCache<4>`, testar **`std::memcmp` direto na via mais recente (MRU)** sem calcular `CityHash64`; calcular `CityHash64` só no miss da via MRU para filtrar as outras 3 vias (leitura única no hit comum).
  - **`BC4-D3` (aceito):** teste TSan de `QC-1` inclui produtor simulando **`R`** (serializado com `E` via `CatchUpRender`/pacotes) além de `E` e da thread de fences.
  - **`BC4-D4` (aceito):** atualizar o item 3 de `ring_shortcuts` em `docs/env-switches.md` no mesmo commit de `QC-1`.

### 32.101 Relato: micro-delta final do Bloco Crítico 2 (codador, 2026-11-22; `861c61f7..8d67976e`)

```text
Item: BC2-B6 e BC2-D3. Commits: `861c61f7..8d67976e` (1 commit de código). Relato: `draw-path-plan.md` 32.101.
Harnesses: frame-stats: 481 casos e 1.346.900 asserções por build em O2, TSan e ASan/UBSan. O2 passou na repetição do mesmo binário com seed 12334111. Duas asserções de escalonamento preexistentes (WaitForAllPosted e RingPublish) falharam na primeira execução. Sonda com o ramo postado de SyncValues e gravador substituto: alvo válido grava uma cópia. Ausência no primeiro valor ou após um válido publica o halt e deixa o lote sem gravação.
Mutações: 4 de 4 derrubadas por asserção, controle 0 de 69. O mutante específico de BC2-B6 restaurou MarkAsWritten.
msvc-check: sobre 1a7170e, 4 de 4 arquivos verificados, 0 achados. docs_check e code_index sem problemas.
Não compilou na nuvem: build completo do emulador, incluindo vk_rasterizer.cpp e vk_query_cache.cpp. A nuvem conferiu a sintaxe.
Só o Windows confirma: build, imagem e A/B na sacada do Ocarina (32.81).
Custo esperado: elimina as marcas de escrita e o agendamento de download por página na obtenção do WFI. Falta medir no Ocarina.
Lacunas locais decididas: a escolha da operação é uma constante exercitada no harness. O teste modela o despacho de ObtainCPUBuffer e usa as estruturas reais de faixas, registro de escritas e mutações LW-2. A base 861c61f7 só acrescentou docs sobre 1a7170e.
Parei por: fim da entrega.
```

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

### 32.104 Parecer dos diffs do Bloco Crítico 3 sobre `5100ba39` (revisor, 2026-11-22)

**Veredito:** LW-2b e FM-1 aprovados no diff. BC-U2 bloqueado. [B] aberto: BC3-B7.

- **LW-2b:** `ListPageCopies::NoteMutation` arredonda a escrita de CPU para fora em palavras de 4 B.
  `RecordCopy` desconta as palavras tocadas desde o produtor. `ServeListPagesFromCopies` exige cobertura
  de todas as palavras com proveniência da GPU, e `Compose` mantém o resto da cópia de submissão.
  Os testes relatados cobrem sobreposição alinhada e desalinhada, escrita antes de `RecordCopy` e os stales integrais.
- **FM-1:** os três pontos de `maxwell_3d.cpp` e o de `macro.cpp` emprestam lambdas nomeados durante a execução.
  O construtor de `MemoryReadView` recusa temporários e exclui o próprio tipo do overload genérico. `FrontRunMacro`
  e `FrontRunOnBack` usam `params` da escolha da rota até execução, enfileiramento, verificação e consumo. A fila
  copia os argumentos em `DeferWords` antes de o span expirar. O relato inclui 1-shot para `on` e `verify`.
- **[B] BC3-B7 (BC-U2):** os testes de geração por escritor exigidos em 32.92 item 3 não protegem quase nenhum
  dos novos sítios. `uniform_stream_reuse.cpp` passa sete rótulos/faixas à mesma chamada direta de
  `RaiseDirtyGenerationRange`. Retirar a chamada de produção em `InlineMemory`, `DMAClear`, `DMACopy`,
  `DownloadBufferMemory`, no download de textura ou em `remap_const` deixa essas asserções intactas.
  `cache_hooks.cpp` verifica a chamada do corpo extraído de `CachedWriteMemory`. Os mutantes novos do keep
  alteram as condições do lookup/hash/bypass, sem passar pelos outros escritores. **Fecha quando:** há um caso
  por escritor exigido que passa pelo caminho integrado ou corpo de produção extraído e falha se sua notificação
  for removida, com endereço e extensão conferidos para os caminhos de DMA e texturas.
- **BC3-D17 conferido:** o caso concorrente usa `MemoryTrackerBase` e `UniformKeepTable` reais com mutex e
  threads de teste. O bypass `8/64` precede as consultas de `BindStreamUniformKept`; o log diferencia `keep`
  de `keep-verify` e registra a mitigação. O padrão permanece `off`.
- **[D] BC3-D18:** as subidas novas de geração também rodam com `keep` desligado. O custo no caminho
  comum ainda é hipótese e entra no A/B com `off`. O ganho do modo depende da taxa de acerto de 32.92.
- **Fora do diff:** a marcação de destinos WFI em E foi retirada em 32.100. Vale o contrato de propriedade
  revisado em 32.102 e permanece a conferência de `keep-verify` com WFI no Combo após o delta.

**Rodou:** leitura dos três diffs, chamadores, casos e mutantes registrados em 32.97. **Não rodou:** baterias
já relatadas, build MSVC, Vulkan e jogo.

### 32.105 Parecer do diff de TC-M1 sobre `ee013c23` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: BC4-B1 e BC4-B2.

- **[B] BC4-B1:** o limite de uma via grande por grupo não é invariante do cache. `HandleTableCache::Fill`
  promove o LRU nas pequenas e sobrescreve a via atualmente MRU nas grandes (`handle_table_cache.h:127`).
  Alternar entradas pequenas e grandes leva conteúdo grande a cada via promovida. Uma sonda no cabeçalho real
  deixou quatro vias com 65.537 B cada no mesmo grupo. O teste existente alterna apenas tamanhos grandes até a
  última inserção grande e passa para pequenas na sequência. Os chamadores atuais normalmente calculam um span
  fixo por descritor. O contraexemplo é do contrato de retenção `32.96` no helper. **Fecha quando:** no máximo
  uma via por grupo retém storage de tabela acima do cap, inclusive em alternância com pequenas. Cubra a
  sequência mista e a retenção de capacidade.
- **[B] BC4-B2:** o miss expõe a entrada antes de terminar `CompactTextureTable::Build`. `Fill` publica chave,
  bytes e `valid` (`handle_table_cache.h:133–139`) e os corpos Vulkan chamam `Build` em seguida
  (`vk_graphics_pipeline.cpp`, lambdas `buffer_handles` e `cbuf_handles`). Com falha na primeira reserva
  de `Build`, a sonda obteve hit com `element_tics` vazio. R pode continuar a fila após uma exceção de pacote
  (`render_thread.h:562–570`), portanto a entrada incompleta pode ser consumida pelo próximo draw. A proteção
  contra `InvalidExclusion` funciona porque o erro vem antes de `Fill`. **Fecha quando:** um erro em `Fill` ou
  `Build` deixa o slot anterior coerente ou o invalida até uma construção completa. Cubra exceção, nova busca
  da mesma chave e preservação do caminho de patch no sucesso.
- **BC4-D2 conferido:** o MRU usa comparação direta antes de hash. O limite de bytes da decodificação satura
  em `u64`, `InvalidExclusion` preserva o LRU e a reconstrução bem-sucedida preserva `descriptor_cache` com
  `current = false`. `patchable` confere `rescaled_elements` e o memo compacto ocupa 8 B por entrada, com
  limpeza dos tags no wrap `u16` e fallback largo para tabelas grandes.
- **[D] BC4-D5:** a decodificação içou os limites, e a verificação de exclusões ainda usa o laço genérico por
  elemento no caso `active_count == 0`. O perfil de R e a inflação de pares no FE continuam nos portões de 32.96.
- **Fora do diff:** `QC-1` segue em implementação.

**Rodou:** leitura do diff e duas sondas C++ no cabeçalho real, com 4 vias grandes e 1 hit após falha de alocação.
**Não rodou:** suíte nativa completa, mutantes, build MSVC, Vulkan e jogo.

### 32.107 Parecer do diff de QC-1 sobre `ddd21ab` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: BC4-B3 e BC4-B4.

- **[B] BC4-B3:** quando a piscina está vazia, `PullSpareOperations` faz a nova reserva de 64 elementos depois de
  transferir a lista para `pending_operations`, mas antes de enfileirar a fence (`fence_manager.h:141–153,389–393`).
  A falha deixa uma lista sem fence e, no modo assíncrono, também mantém `guard` travado. Com falha única injetada
  nessa reserva, o modo assíncrono capturou `bad_alloc` e excedeu o prazo de 2 s ao sair de escopo. No modo síncrono,
  um segundo envio seguido de dreno executou a operação da fence abortada e deixou a da fence válida pendente
  (contagens 1 e 0). No pai, houve encerramento normal e contagens 1 e 1. **Fecha quando:** uma falha no caminho frio
  mantém o par fence/lista, a contagem e o trabalho coalescido coerentes, e libera o lock. Reproduzir o erro e
  conferir progresso e publicação em ordem nos dois modos.
- **[B] BC4-B4:** devolver uma lista pode alocar em `spare_operations.push_back` (`fence_manager.h:308,400–404`).
  A falha injetada no primeiro crescimento da piscina chamou `std::terminate` na thread de fences. No pai a
  thread sobreviveu. No modo síncrono, a mesma devolução fica depois de consumir a lista e antes de retirar a
  fence (`:278–292`), deixando as filas desalinhadas se propagar a exceção. **Fecha quando:** o retorno de uma lista
  à piscina pode falhar sem interromper a retirada da fence, com cap preservado e sem devolver callables vivos
  sob o lock. Cobrir o crescimento da piscina nos dois modos.
- **BC4-D3 e BC4-D4 conferidos:** o teste usa o gestor real, com E e R alternando a produção e a thread de fences
  concorrente; o relato registra TSan sem corridas. O item 3 de `ring_shortcuts` mudou no mesmo commit.
  A operação guarda `QueryLocation::raw`, usa o índice que o produtor atribuiu e só é construída nas rotas de
  entrega. O retorno imediato de `Payload` não a constrói. Os três `static_assert` constam no template.
- **[D] BC4-D6:** os 1.000 ciclos de alocação usam só `SyncOperation`, no modo síncrono, e contam pedidos de
  pelo menos 1 KiB. Isso cobre a reserva do vetor, mas não mede a disponibilidade das listas recicladas quando
  o produtor e a thread de fences disputam o avanço nem alocações menores do callable no MSVC. Conferir no
  perfil de Ocarina sem stats (32.96 e 32.100), incluindo `Accurate` e `Low`.

**Rodou:** leitura do diff e três sondas de falha de alocação em C++ com o `FenceManager` real, cada uma com
o pai como controle e as dependências do harness. **Não rodou:** baterias relatadas em 32.103, build MSVC e jogo.

### 32.109 Parecer do delta de BC-U2 e TC-M1 sobre `4a080a3a` (revisor, 2026-11-22)

**Veredito:** BC-U2 e TC-M1 bloqueados. [B] abertos: BC3-B7 e BC4-B1. BC4-B2 fechado.

- **[B] BC3-B7 (delta incompleto, `59c30638`):** os casos extraídos de `InlineMemory`, `DMAClear`,
  `DMACopy` e `DownloadBufferMemory` cobrem o aviso e as faixas (incluindo os dois ramos de download).
  A fence real também entrega o callback ao buffer cache. Para o download de textura e `remap_const`,
  o caso C++ exercita o helper isolado; a ligação de produção fica só no teste de substring de
  `keep_sites.py:65–68`. Em cópias locais, comentar a chamada de `NoteMappedGuestWrite` em
  `texture_cache.h:1360` e pôr `if (false)` antes de `NoteDirectGuestWrite` em `maxwell_dma.cpp:114`
  passaram na checagem. São dois casos sem aviso em tempo de execução. **Fecha quando:** executar os ramos
  reais ou os corpos extraídos do download e do `remap_const` até o callback, conferir faixa e fazer a
  asserção falhar ao desativar cada aviso. O helper isolado já cobre a divisão em segmentos.
- **[B] BC4-B1 (delta incompleto, `aee34125`):** o marcador `large_way` segue `view.size()`
  (`handle_table_cache.h:157–177`), mas a regra cobre capacidade retida. No STL do VS 2022 17.14,
  `vector::assign` em range contado cresce por `max(novo_tamanho, capacidade + capacidade/2)`.
  Preencher quatro vias novas com views de 48 KiB e depois substituí-las, por LRU, por quatro views
  distintas de 56 KiB deixa 72 KiB em cada via, com `large_way == kNoWay`. É um contraexemplo
  derivado do STL alvo, sem execução no MSVC. A sequência pequena/grande do harness em Linux
  cobre a classificação da view, mas não força esse crescimento. **Fecha quando:** toda via comum
  respeita o teto de armazenamento inclusive sob crescimento geométrico, e o teste cobre substituições
  abaixo do cap cujo crescimento cruzaria o limite. [STL do VS 2022 17.14](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/vector#L1420)
- **BC4-B2 fechado:** os quatro chamadores passam `Build` ao `Fill`; a validade só é publicada após o
  retorno. A sonda com o cabeçalho real obteve miss após falha na cópia dos bytes e após falha em
  `Build`, com hit e tabela preenchida após tentar novamente. A reconstrução comum preserva a trilha
  de patch; liberar uma via grande para uma pequena devolve também seus descritores.
- **BC4-D5 conferido:** `active_count == 0` seleciona a especialização sem laço de exclusões, tanto na
  leitura direta quanto no fallback. Os deltas não acrescentam pacotes, drenos, chamadas a
  `CatchUpRender` ou refreshes de orçamento nos pontos da seção 7 de `critical-path-study.md`. Medir
  alocações e reconstruções de TC-M1 em R, e julgar tempo de quadro e cauda na Base+`pin`, conforme
  32.96/32.100.

**Rodou:** checagem estrutural e dois controles com aviso desativado; sonda C++ de falha em dois pontos
e nova tentativa; O2 de fences e helper (16 casos / 175 asserções); leitura do STL do MSVC.
**Não rodou:** baterias completas já relatadas em 32.106, build MSVC/Vulkan e A/B em jogo.

### 32.111 Parecer do delta de QC-1 sobre `abade68e` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: BC4-B5 (tardio). BC4-B3 e BC4-B4 fechados.

- **BC4-B3 fechado:** a reserva de 64 operações roda após enfileirar e contabilizar a fence e, no assíncrono,
  liberar `guard` e notificar a thread. Injetar falha preservou FIFO e progresso nos dois modos. Uma sonda
  nova parou o alocador durante a reserva: a fence publicou ainda com o produtor parado no delta e só depois
  de soltá-lo no pai. Conferi o teste de duas fences, com `FlushCoalesced`, e o mutante que propaga a falha.
- **BC4-B4 fechado:** devolver a lista usa atribuição entre vetores já construídos com o mesmo alocador, sem
  crescimento do pool. O limite é de 16 listas e capacidade de 4.096 operações em cada. Os callables são
  destruídos antes da devolução e fora de `guard` nos dois modos. Conferi a sonda de falha na antiga primeira
  alocação do pool e o mutante que volta a alocar ao devolver.
- **[B] BC4-B5 (tardio):** retirar uma lista ainda aloca sob `guard` em MSVC Debug. `PullSpareOperations`
  cria `OperationList{}` na via fria e usa `std::exchange(slot, OperationList{})` na via quente
  (`fence_manager.h:149–152,402–406`). Com `_ITERATOR_DEBUG_LEVEL=2`, o STL aloca um proxy no construtor
  padrão e outro no construtor de movimento de `vector`. A remoção quente ganhou pelo menos o proxy do
  vetor vazio passado ao `exchange`. Uma falha em qualquer desses construtores `noexcept` termina o
  processo antes do tratamento de `bad_alloc` da reserva. Debug usa o runtime de depuração
  (`CMakeLists.txt:198–207`). Evidência por leitura da implementação do STL, sem execução no MSVC.
  **Fecha quando:** a retirada fria e a quente usam apenas objetos já construídos (por exemplo, troca direta
  entre vetores existentes), sem alocar proxy no caminho do pool sob `guard`. Verificar ambas com iteradores
  de depuração. [Construtores no STL 17.14](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/vector#L670) · [Alocação do proxy](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/xmemory#L1219) · [Padrão de Debug](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/yvals.h#L103)
- A seção 7 de `critical-path-study.md` segue coberta pelos mesmos pontos de chamada. O delta reutiliza
  a aquisição de `guard` e não adiciona pacotes nem esperas F/E/R. O perfil de alocações, `E + Park` e
  cauda no Ocarina continuam pendentes conforme 32.108.

**Rodou:** três modos da sonda de 32.107; sonda nova da reserva parada com o pai como controle; leitura do
diff, testes, mutantes e STL do MSVC. **Não rodou:** baterias completas de 32.108, MSVC e A/B no jogo.

### 32.110 Relato: micro-delta final `BC3-B7` e `BC4-B1` (codador, 2026-11-22; `ab6dd49`, `df7e877`, sobre `ee9614b`)

```text
Item: BC3-B7 + BC4-B1 (32.109). Commits: `ab6dd49` BC3-B7 e CRLF, `df7e877` BC4-B1 (2 de código). Relato: `draw-path-plan.md` 32.110.
Harnesses: gpu-written-lists-harness `run.sh`: 74 casos / 63.073.724 e 22 de hooks / 583.410 (O2 e ASan/UBSan, ordem declarada e sementes 11 e 12; 2 casos novos `[keep-writers]`). native-shader (`[handle-table-cache]`, `[buffer-texture-record]`, `[buffer-texture-view]`): 31 casos / 5.656.000 em O0 (`ir_suite.sh`), O2 e clang ASan/UBSan (só o TU de teste; o UBSan do GCC recusa os `constexpr` do lowering). frame-stats-harness: 487 casos / 1.347.100 em O2, TSan e ASan/UBSan (fmt 10); o `ring_publish.cpp:181`, sensível a tempo, falhou no ASan com a CPU ocupada pelos mutantes e passou na repetição com ela livre.
Mutações: BC3-B7: 9 novos `keep-texture-*`/`keep-remap-const-*` em `hooks_mutants.py` (chamada comentada, `if (false)` antes do aviso e da chamada ao rasterizador, endereço e extensão errados, componente de 2 bytes sem aviso) e 3 antigos, derrubados por asserção. BC4-B1: 2 novos `b1-small-*`; bateria inteira de `handle_table_cache_mutants.py`: 31 do cache e 10 do compact, todos derrubados (o padrão de `b2-key-kept-from-the-failed-build` perdeu a linha do `assign`, separada pelo `reserve`; mesmo efeito).
msvc-check (base `ee9614b`): 3 arquivos verificados, 0 achados.
Não compilou na nuvem: `texture_cache.h` e `maxwell_dma.cpp` inteiros (os dois blocos rodam extraídos); `vk_graphics_pipeline.cpp`.
Só o Windows confirma: o build com `texture_cache.h` em CRLF; os gates de TC-M1 e o `keep-verify` de BC-U2 (`windows-pending.md`).
Custo esperado: BC3-B7 nada no caminho; BC4-B1 só no miss que cresce uma via pequena (um `reserve` sem cópia, no lugar do crescimento do `assign`). Nada medido.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **BC3-B7:** `extract_hooks.py` copia sem mudança o `else` do ramo assíncrono de `PopAsyncFlushes` e o trecho de
  `MaxwellDMA::Launch` do `auto& accelerate` ao fim do bloco do `remap_const`; `cache_hooks.cpp` os roda com uma
  memória em páginas de 4 KiB (uma sem endereço de dispositivo) até o callback. `keep_sites.py` ficou só com o
  `NoteDirectGuestWrite` do rasterizador. CRLF: `file` mostra `with CRLF line terminators`; o diff contra
  `59c3063~1` são só as 3+5 linhas do aviso.
- **BC4-B1:** `HandleTableCache` ganhou o parâmetro `Bytes` (padrão `std::vector<u8>`; produção inalterada, `HandleTableCache<4>`)
  para o teste pôr um vetor com o crescimento do STL do VS 2022 17.14. O `assign` em faixa contada cresce por
  `_Calculate_growth` e o `reserve` por `_At_least` (verificado no `stl/inc/vector` da tag `vs-2022-17.14`, linhas 1420–1434
  e 1723–1731). Que `_Allocate_at_least_helper` com `std::allocator` devolve exatamente o pedido é hipótese: não abri o `xmemory`.

### 32.113 Parecer do micro-delta de BC-U2 e TC-M1 sobre `6b0d1f85` (revisor, 2026-11-22)

**Veredito:** BC-U2 e TC-M1 aprovados no diff. [B] abertos: nenhum.

- **BC3-B7 fechado (`ab6dd495`):** regenerei os includes. O teste compila o `else` real do download de
  buffer e o ramo real de `remap_const`, da condição de entrada ao aviso, com memória e rasterizador
  substitutos. Os casos verificam endereço e extensão por segmento, página sem endereço de dispositivo,
  componentes de 1/2 B, e o encaminhamento de 4 B ao clear acelerado. Os nove mutantes relatados incluem os
  dois escapes de 32.109: comentário e chamada desativada. `keep_sites.py` continua só na ligação do
  rasterizador ao buffer cache. Conferi CRLF nas 3.990 linhas de `texture_cache.h`, com conteúdo idêntico
  ao pai após normalizar as terminações.
- **BC4-B1 fechado (`df7e877f`):** no STL alvo, `reserve` chama `_Allocate_at_least_helper`. Em C++20
  (configuração do projeto), o helper usa `allocate(_Count)` sem mudar a capacidade pedida; o próprio
  `std::allocator::allocate_at_least` também devolve a contagem exata no ramo C++23. Assim o `assign`
  da via pequena já cabe e não aciona o crescimento geométrico. O modelo exerce o `Fill` real e
  reproduz 72 KiB sem a correção. A sonda adicional injetou falha no novo `reserve`: a via afetada
  fica inválida, outra via mantém o hit e a tentativa seguinte publica normalmente. BC4-B2 preservado.
  [vector::reserve](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/vector#L1723) · [Helper no STL](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/xmemory#L2292)
- **Caminho crítico:** o micro-delta não adiciona espera, pacote ou refresh de orçamento nos pontos
  da seção 7 de `critical-path-study.md`. Rodar `keep-verify` na Base+`pin` e no Combo com WFI.
  Em TC-M1, conferir reconstruções/alocações, tempo de quadro e cauda na Base+`pin`, saldo no Combo
  e pares no FE, conforme 32.96/32.100.

**Rodou:** extração (14 funções e 2 blocos), controle de CRLF, autochecagem de `keep_sites.py`,
sonda C++ de falha na reserva e leitura do STL. **Não rodou:** baterias já relatadas em 32.110, build MSVC
e A/B em jogo.

### 32.112 Relato: micro-delta final `BC4-B5` (QC-1) (codador, 2026-11-22; `0991ef8`, sobre `f125765`)

```text
Item: BC4-B5 (32.111). Commits: `0991ef8` (1 de código). Relato: `draw-path-plan.md` 32.112.
Harnesses: query-publication `fence.sh`: 16 casos / 179 asserções em O2, ASan/UBSan e TSan, ordem declarada e sementes 11 e 12, 0 races; 1 caso novo. query-segments: 36 / 1.412.666 e progress 13 / 96 nas 3 builds.
Mutações: 2 novos (`bc4b5-hot-take-by-exchange`, `bc4b5-cold-take-fresh-list`) e 10 `qc1-*` de reciclagem (2 com o padrão ajustado ao `TakeSpareOperations`), todos derrubados por asserção; controle 0/15.
msvc-check (base `f125765`): `fence_manager.h` verificado sem achado; os 14 achados são do `fence_manager_deferred.cpp` compilado sem o `stub/` do harness (o arquivo não está no CMake); com o stub, `clang++ -fsyntax-only -Wall -Wextra -Wshorten-64-to-32` sem aviso.
Não compilou na nuvem: build MSVC Debug com `_ITERATOR_DEBUG_LEVEL=2`.
Só o Windows confirma: zero proxy alocado na retirada em Debug; o perfil de alocações e o A/B de 32.108.
Custo esperado: menos que antes na retirada (um `clear` e um `swap` no lugar de duas construções e uma atribuição). Nada medido.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Teste:** o proxy do MSVC Debug é modelado por um alocador de teste (`Traits::OperationAllocator`, lido por
  `FenceOperationAllocator`; produção segue com `std::allocator`) que conta cada construção de lista. O caso mede um
  `SignalFence` inteiro sem fence liberada, com o pool vazio e com uma lista quente, e exige exatamente 1 construção.
- **Surpresa, fora do escopo de B5:** essa construção que sobra é o `pending_operations.emplace_back(std::move(uncommitted_operations))`,
  também sob `guard`. No MSVC Debug, o construtor de movimento do `vector` (`noexcept`) aloca o proxy, e falhar ali também
  termina o processo. O `deque` pode ainda alocar um bloco. Não mexi: vai ao planejador.
