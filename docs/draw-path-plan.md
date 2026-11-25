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
| SP | pipeline sem parada global e Trás mais leve | `base-nova` 32 a 34 ms. Travamento ao fechar, crash ao parar e travamento na abertura corrigidos (32.210, 32.213), falta Windows. `gsn`, `upm` e `rcc` retirados. **Terminar a base nova:** virar padrão (codador), revisão, rodada final | 32.205 a 32.213; `critical-path-study.md` 9 |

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
### 32.201 Leitura de 32.200 e o desenho curto da promoção da base nova (planejador, 2026-11-25; logs `699e1a2`, guardados em `docs/logs/2026-11-25-iur-a437a98/`)

- **`inline_upload_runs=run`: −2,2 ms, medido.** Dois pares alternados: 36,3 contra 34,1 ms, ruído 0,3 e 0,2 ms; o upload
  inline cai de 9,8% para 3,5% da trás; sequências de ~40 palavras; os dois contadores de erro em 0; imagem igual.
- **O que sobra de alcance da render pela trás** (`E caught R up by entry`, igual nos dois braços, ~3.400/s): query 1.535/s
  (9,7 ms/s parada), espera de ocioso 834/s, flush de memória 607/s (4,1 ms/s), cópia 132/s, draw emprestado 123/s.
- **Base nova para promoção, onze políticas** (as dez de 32.198 e `inline_upload_runs=run`). Por política, o que é e o
  que a derrubaria:

| Política | Natureza | Medida que a sustenta | Derruba |
| --- | --- | --- | --- |
| `gpu_thread_placement=pin` | afinidade, só Windows | Base `pin` (34) | quadro pior em CPU com menos núcleos físicos |
| `render_thread=on` | mitigação declarada (PD-2) | Combo (29 a 32) | imagem errada ou dono violado (`owner checks` ≠ 0) |
| `macro_query_reads=stale` | **relaxado declarado** | PD2-E5-M1 (32.20) | macro que lê contador e decide imagem |
| `gpu_written_lists=indirect` | exato por construção (SL-5) | 32.158 | `verify` com diferença |
| `front_wake=event`, `acquire_equal=latched`, `front_release_notes=all` | SL-1, 3, 4; leitura sem trava declarada no 3 | 32.156, 32.173 | travamento de canal (alarme de 1 s) |
| `qmd_read=inline` | exato por construção | 32.169 (`verify` 0) | `verify` com diferença no escopo inline |
| `native_acquire_fences=idle` | **só com as armadilhas ativas no canal** | 32.194, 32.197 | imagem errada em título sem armadilhas |
| `native_read_back=trap-early` | resíduo declarado (escrita da CPU segurada sobrescrita no pouso) | 32.189, 32.194, 32.197 | `trap-early-check` com diferença; brilho errado |
| `inline_upload_runs=run` | exato (mesmos bytes, mesma ordem) | 32.200 | os dois contadores ≠ 0 |

- **Regra que a promoção acrescenta:** `idle` vira efetivo só num canal em que `native_read_back` arma (canal nativo);
  fora dele vale `quiet`, com o log dizendo qual valeu. Sem isso, um título de Switch 1 perderia o dado que a espera
  entregava (V1.5). Precisa de código (pedido ao codador) e de um jogo de Switch 1 medido antes do `main`.
- **Revisão do diff:** das armadilhas de leitura (32.182, 32.186, 32.188), do `inline_upload_runs` (32.199) e das SL-1,
  3, 4 e 5, que nunca passaram pelo revisor (`inbox/reviewer.md`, depois do DS-1).
- **Até a revisão:** a base fica como perfil (`play` não muda); o testador mede sempre com ela como controle.

### 32.204 Relato: a trás segue sem alcançar a render em liberações de payload e flushes limpos (`render_catch_ups=cut`) (codador, 2026-11-25; `58d9523b..f439e156`)

Experimento do pedido de 32.201 (`E caught R up by entry`: query 1.535/s, flush de memória 607/s). Política e linha:
`env-switches.md`.

```text
Item: alcances em query e flush (32.201). Commits: `58d9523b..f439e156` (3 commits) e o deste relato.
Harnesses: policy-harness: 134 casos / 2.700 asserções, -O2 e ASan+UBSan, três ordens, mais os isolados;
  frame-stats-harness: 545 casos / 1.356.939 asserções, -O2, TSan, ASan+UBSan ([render-catch-ups]: 9 casos / 96 asserções);
  back-stats-harness: 48 casos / 1.279 asserções.
Mutações: 44 de 44 derrubadas por asserção (render-catch-ups-mutants.py); controle 0 de 9.
msvc-check: base `62a6eea4`: 0 achados nos arquivos do emulador.
Não compilou na nuvem: os corpos novos de `vk_rasterizer.cpp` e `QueryCacheBase::WordHeldByOtherCounter` (só o msvc-check).
Só o Windows confirma: quadro e imagem do Ocarina com `base-nova rcc`; `rccv` com diferenças 0.
Custo esperado: desligado, uma comparação de modo em Query, QueryAtDevice e FlushRegion e uma leitura de flag em
  SignalFenceCoalesced; ligado, por liberação e por flush, quatro bits de página, o mapa de reports sob a trava do query cache.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Por que a trás alcançava:** em `Query`/`QueryAtDevice` (contador que a render não posta) a trás roda o report e o query
  cache e o agendador são da render enquanto ela toca; em `FlushRegion`, o download grava no agendador e lê o que a render
  ainda grava. Leitura do código: a liberação de payload com cerca não atrasada (`FenceManager::SignalFenceCoalesced` roda a
  operação na hora) ou sem cerca (publicação adiantada) só escreve uma constante e toca o streamer de payload, que é da trás;
  o flush de páginas sem nada da GPU não grava nada.
- **Condições (`render_catch_ups.h`, `DecideRelease`, `DecideFlush`; motivos na linha):** liberação: payload, endereço,
  `release_landing=at-once`, cerca não atrasada (ou ordem de query não exata sem cerca), sem marca de report postado ou
  carregado nos 4 ou 16 bytes, sem report de outro contador registrado na palavra (`QueryCacheBase::WordHeldByOtherCounter`:
  o `ObtainQuery` da publicação adiantada leria um streamer que a render cresce). Flush: `gpu_written_lists` ligado,
  `macro_query_reads=stale` (marca os render targets), marcação certa, nenhuma marca de report, imagem ou render target, sem
  bit de página escrita pela GPU, sem report registrado (`AnyQueryIn`). O `SignalFenceCoalesced` interno pula o alcance só
  dentro do escopo do corte e só se a cerca continua não atrasada.
- **Fora, com o motivo:** espera de ocioso (834/s): a recusa `other sync` vem do `GuestStreamer`, que põe toda liberação de
  payload em `pending_sync`, e o `SyncWrites` grava cópias no agendador; postá-la à render pede outro desenho. Reset e report
  de amostras recusados pelo orçamento (o `ResetCounter` era 1,0% da trás na captura de `b926b3c`) ficam como `not payload`;
  `GetFlushArea`, `MustFlushRegion`, `FlushRegionForRead` e as leituras de lista ficam como estavam.
- **Estimativa por leitura (hipótese):** na captura de `b926b3c`, alcance pela liberação do puller 1,6% da trás, pelo
  `ProcessQueryGet` 0,8% (parte é amostra recusada) e pelo flush das leituras de macro 1,9%; o corte pega a liberação toda e
  o flush cujas páginas estão limpas. Da espera, até ~5 ms/s em query e ~3 ms/s em flush, se a render não for alcançada logo
  depois por outro sítio; o `SyncViewEngine` (~1%) some com cada alcance cortado. Os motivos da linha dizem a parte real.
- **Riscos:** imagem: o jogo vê a liberação antes de a render gravar os draws anteriores; a CPU do jogo que reescreve uma
  textura que um desses draws envia entra com os bytes novos (declarado; o `verify` não vê). Ordem: menos alcances deixam o
  orçamento de amostras sem nova leitura por mais tempo; recusas de amostras podem subir (`not payload` e
  `run on E for samples room`). Valores: a liberação escreve a mesma constante; o flush cortado não teria download.
- **Lacuna decidida:** o `FlushRegion` cortado não roda o `TakeNativeFailures` nem avança o teto de ticks; o próximo alcance
  faz os dois.
- **Rodada do Windows:** Ocarina, duas `medio` por braço alternadas, `base-nova` contra `base-nova rcc`, mais uma
  `base-nova rccv`. Ver: quadro e `1% low`; `E caught R up by entry` e `E park sleep` (query e memory flush); linha
  `Render catch-ups` (cortes, `R behind`, motivos); `run on E for samples room`; `[RenderCatchUps]` com `LOG_ERROR` (0) e a
  linha do `rccv` com diferenças 0; imagem a olho no print.

### 32.205 Parecer sobre a revisão de rota da Carbon: o próximo bloco é o lado de buffers do draw (planejador, 2026-11-25; captura `anexo-perfil-cpu-nrte-b926b3c.json.gz`, log `160243`)

- **Concordo com o rumo:** com a trás saturada, o maior bloco dela é `GraphicsPipeline::ConfigureSplitImpl` (~20% da trás,
  ~6 ms; conferido na captura), e ninguém o atacava; o pedido de query e flush (32.204) vale pouco (~3,6%).
- **Ressalva:** no lado de buffers estamos perto da referência (`MemStage::FillDrawHere` 5,3 ms no Fritchii v6.2, 32.168);
  o ganho vem de custo nosso que ela não tem, não de igualar a forma. Os cortes propostos são desse tipo.
- **Teste sem código, na rodada seguinte:** `uniform_stream_reuse=keep` sobre `base-nova` (julgado em 32.148 sem a trás
  saturada) e `keep-verify`.
- **Pedido ao codador (experimentos desligados, exatos por construção):** (a) `PrepareGroupedStorage` só quando algum
  storage binding do draw não é contíguo (hoje roda em todo draw e dispatch nativo; `no contiguous run` 0 no log);
  (b) memo de tradução por página e reaproveitamento do `BufferId` do slot quando a faixa nova cai no mesmo buffer
  (`uniform binds hits 73,6, misses 478,8` no log), validado por geração do mapa e por `binding_epoch`; (c) modo de
  controle do `verify` de `draw_handoff` que compara `walk` com `walk`, para decidir as 31 diferenças de 32.195.
- **Antes da promoção:** uma partida `trap-early-check` (`nrtec`) no Ocarina com 0 diferenças.
- **Previsões da Carbon (28,5 a 30 ms com este bloco, 21 a 24 depois):** hipótese; a soma de cortes por perfil já errou
  antes (P-4, 32.164) quando a espera escondia o trabalho, mas hoje a trás está saturada e os cortes têm virado quadro.

### 32.206 Rodada do Windows de 32.204 e 32.205: `rcc` empata com o `base-nova`, `keep` fica 1,6 ms mais lento, as conferências dão 0 (testador, 2026-11-25; build `74e394fc`, `Release`; logs `db5a540`)

Ocarina embaixo da sacada, onze `medio` na mesma sessão, pela rota (`7fa73bf5`), nenhum comando dentro da janela.
Janela de 30 s, de 5 a 35 s depois do `wait_stable` (do `quit` menos 36 ao `quit` menos 6); linhas, média da janela.
Imagem a olho no print da cena: igual em todas. `keep`, `keep-verify` e `trap-early-check` foram digitados como
`custom` (o `keep` somado ao `base-nova`; o check com a política inteira, trocando `trap-early`).

| Partida | Log | Quadro | `1% low` | `>40 ms/min` | Draws/quadro |
| --- | --- | --- | --- | --- | --- |
| `base-nova` (1) | `171146` | 34,1 ms | 23,0 | 18 | 25 |
| `base-nova rcc` (1) | `171330` | 34,5 ms | 22,3 | 32 | 18 |
| `base-nova` (2) | `171513` | 34,2 ms | 16,3 | 22 | 22 |
| `base-nova rcc` (2) | `171657` | 33,8 ms | 23,8 | 14 | 24 |
| `base-nova rccv` (não conta) | `171841` | 34,1 ms | 24,3 | 14 | 22 |
| `base-nova` (3) | `172120` | 33,7 ms | 18,3 | 8 | 20 |
| `base-nova` + `keep` (1) | `172304` | 35,8 ms | 23,0 | 32 | 24 |
| `base-nova` (4) | `172447` | 34,7 ms | 23,6 | 18 | 19 |
| `base-nova` + `keep` (2) | `172631` | 35,8 ms | 22,4 | 40 | 20 |
| `base-nova` + `keep-verify` (não conta) | `172823` | 37,3 ms | 22,2 | 108 | 21 |
| `trap-early-check` (não conta) | `173422` | ~56 ms (~18 FPS) | | | |

- **`rcc` (32.204):** médias `base-nova` 34,15 ms (1 e 2) e `rcc` 34,15 ms; ruído entre as duas de cada braço 0,1 e
  0,7 ms.
- **Linha `Render thread`, `base-nova` (1 e 2) contra `rcc` (1 e 2):** `E caught R up` 3.440 e 3.400/s contra ~2.400 e
  2.540/s; por entrada, `query` 1.490 e 1.510/s contra ~810 e 783/s, `memory flush` 606 e 604/s contra ~312 e 313/s.
  `E park sleep by site` (ms/s): `query` 10,2 e 10,0 contra 1,7 e 1,76; `memory flush` 7,6 e 5,5 contra ~0,1 e 0,02;
  **`wait for idle` 0,75 e 0,6 contra 10,4 a 11,9 e 10,6**. `E slept` 20,7 e 18,2 ms/s contra ~15 e 15,7 ms/s.
  `run on E for samples room` 1.710 e 1.680/s contra ~1.500 e 1.690/s.
- **Linha `Render catch-ups` (`rcc` 1 e 2):** liberações cortadas 2.940 e 2.990/s (`R behind` 1.010 e 1.040/s); flushes
  cortados 2.270 e 2.300/s (`R behind` 302 e 315/s); alcançadas por motivo: `no address` 290 e 296/s, `marking
  uncertain` 1,5 e 1,6/s, os outros 0/s. **`rccv`:** comparados 5.240/s, diferenças 0 na janela e 0 no total; a única
  linha `[RenderCatchUps]` é o anúncio do modo, em `Info`.
- **`uniform_stream_reuse=keep` (32.205):** médias `base-nova` 34,2 ms (3 e 4) e `keep` 35,8 ms (as duas iguais): 1,6
  ms mais lento. Na linha `Uniform stream reuse` do `keep`: mantidos 90 e 89 mil/s, desviados 273 e 271 mil/s, faltas
  `untracked` 35 e 34 mil/s. **`keep-verify`:** `verify mismatches` 0 nas 19 linhas da sessão.
- **`trap-early-check`:** `checked reads` ~1.250/s na cena (4,3 MiB/s), `differing 0 reads, 0 bytes` nas 51 linhas da
  sessão. A cena roda a ~18 FPS, fora da faixa do `wait_stable` (25 a 50 ms): a rota parou ali, e o `quit` foi dado à
  mão depois de mais de 40 s na cena (sem janela de quadro).
- **Travamento ao fechar, no `trap-early-check`:** a mesma assinatura de 32.195 (`Force stopping EmuThread` duas vezes,
  o `quit`, o fim do FrameStats aos 226,1 s, o processo sem responder); encerrado à força, log salvo. As outras dez fecharam.
- **Ressalvas:** uma partida de cada braço de conferência; draws por quadro diferem (18 a 25).
### 32.207 Relato: o lado de buffers do draw sem a preparação agrupada desnecessária, com memo de página no bind de uniforme e o controle `verify-self` (codador, 2026-11-25; `ddfea7a3..fa218668`)

Três experimentos do pedido de 32.205, **entregues, desligados por padrão**. Políticas, modos e linhas: `env-switches.md`
(`grouped_storage`, `uniform_page_memo`, `draw_handoff=verify-self`); perfis `gsn`, `gsv`, `upm`, `upmv`, `dhs`.

```text
Item: lado de buffers do draw (32.205), (a), (b) e (c). Commits: `ddfea7a3..fa218668` (7 commits) e o deste relato.
Harnesses: policy-harness: 136 casos / 2.771 asserções, -O2 e ASan+UBSan, três ordens, mais os isolados;
  frame-stats-harness: 554 casos / 1.357.054 asserções, -O2, TSan, ASan+UBSan ([grouped-storage] 5 casos / 60,
  [uniform-page-memo] 4 / 47, [draw-handoff] 9 / 2.074); back-stats-harness: 48 casos / 1.279 asserções.
Mutações: 25 de 25 (grouped-storage-gate-mutants.py), 18 de 18 (uniform-page-memo-mutants.py), 29 de 29 e 8 de 8
  (draw-handoff-mutants.py, 5 novas), todas por asserção; controles 0 de 5, 0 de 4, 0 de 9.
msvc-check: base `a3d9d4e5`: 14 arquivos, 0 achados; `--all-lines` em `vk_buffer_cache_base.cpp` (instancia o cache): limpo.
Não compilou na nuvem: os corpos novos de `buffer_cache.h` e `vk_rasterizer.cpp` (só a sintaxe do msvc-check). O
  storage-cache-harness não compila desde a base `a3d9d4e5` (14 erros das leituras de volta: `read_traps_policy`,
  `early_pending`, `NoteGuestWrite`); não rodou.
Só o Windows confirma: o mecanismo, `gsv` e `upmv` com 0 diferenças, a contagem do `dhs`, a imagem e o ganho na trás.
Custo esperado: desligados, um teste de modo por `DoUpdate*Buffers`, um por bind de uniforme que erra o memo exato e um por
  `FindBuffer` de uniforme; ligados, ver abaixo.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **(a) `grouped_storage=needed`, o que a trás deixa de fazer por draw e dispatch nativo:** `PrepareGroupedStorage`
  (`buffer_cache.h`: montar a lista, ordenar faixas, `VirtualRangeCache::Query` por grupo, conferir alias, `FindBuffer`
  por binding) quando `GroupedStorageGate::Decide` acha cada binding nulo ou uma faixa contígua no device, sem sobreposição
  em GPU ou device salvo a mesma faixa. Aí `UpdateStorageBuffers` resolve cada um por `ResolveStorageBinding`, com o memo de
  7.9.37 (na base, sob storage agrupado, o memo nunca rodava: `storage resolution hits 0, misses 0` no log `160243`). Mesmo
  resultado: com grupos de uma faixa a preparação chama o mesmo `FindBuffer(device_addr, size)` por membro.
- **Por que `UpdateStorageBuffers` zerava o `buffer_id`:** a preparação é quem resolve sob storage agrupado; o caminho
  normal só precisa do binding com endereços (postos no bind) e do `ResolveStorageBinding`, que o `needed` volta a chamar.
- **(b) `uniform_page_memo=on`, por bind que erra o memo exato:** o `GpuToCpuAddress` vira a base da última página do
  slot mais o deslocamento (`UniformPageMemo::Slot::Translate`, grão `MemoryManager::TranslationGrainBits`, 4 KiB), e o
  `FindBuffer` do `UpdateUniformBuffers` some quando a faixa nova cabe no buffer que o slot já tinha
  (`KeepUniformBuffer`: canal, `binding_epoch` desde a resolução, binding anterior ainda nele). A referência
  (`fritchii-v6` `c36d853a`, `TranslateBind`) só tem a tradução; o buffer guardado é nosso. O `origin/main` dela
  (`dbd3d091`) não foi lido: o isolamento do worktree recusa git fora dele; li o checkout.
- **(c) `draw_handoff=verify-self`:** `Capture` e `SelfStages` (`vk_rasterizer.cpp`) fazem a varredura dos dois lados, sem
  notas (`DrawHandoff::UsesNotes`); a linha separa as diferenças da captura (`verify_capture_mismatches`) em `verify` e em
  `verify-self`. Leitura do resultado: `dhs` com diferenças na captura parecidas com as 31 do `dhv` põe a culpa na leitura
  dupla; `dhs` em 0 e `dhv` acima põe no `lean`.
- **Estimativa por leitura (hipótese; captura `nrte-b926b3c`, trás ~32 ms por quadro, 1% ≈ 0,35 ms):**
  `PrepareGroupedStorage` aparece com 1,34% inclusivo num só ramo (os outros ficam abaixo do corte de 0,5% da árvore); o
  `needed` tira ~0,4 a 0,7 ms e devolve ~0,1 a 0,2 (portão e memo). `BindGraphicsUniformBuffer` tem 0,9% inclusivo e o
  `FindBuffer` do update não aparece; o `upm` deve render 0,1 a 0,3 ms. Os dois juntos, **~0,4 a 0,8 ms dos ~6**; o resto
  de `ConfigureSplitImpl` é `BindHostGraphicsUniformBuffer` (4,5%: cópia do stream, `ReadBlockUnsafe`), o bind de storage
  e de geometria, que estes cortes não tocam.
- **Lacunas decididas:** (a) a contiguidade vem do `DeviceContiguousSize` (mesmo critério do `Query`: mapeado e device em
  sequência), guardada por posição com a geração; o alias usa o `device_addr` do bind (o da preparação vem do `Query`
  agora; igual na mesma geração, o `gsv` confere); sobreposição parcial em GPU, mais de 32 bindings ou alias de device
  sempre preparam (conservador). (b) o registro do buffer é gravado no `UpdateUniformBuffers` só com a política ligada; o
  slot vive no cache (não por canal), por isso o canal entra na decisão. Dono e thread: os mesmos do memo exato (trás, sob a
  trava do cache).
- **Riscos:** (a) um `buffer_id` errado de storage se o critério de contiguidade divergir do `Query` (`gsv` acusa); (b)
  constante lida de buffer apagado se algum caminho apagar buffer sem mover o `binding_epoch` (hoje `CreateBuffer` e
  `DeleteBuffer` movem; `upmv` acusa); (c) nenhum para a imagem (só controle).
- **Rodada do Windows:** Ocarina, duas `medio` por braço alternadas: `base-nova` (controle), `base-nova gsn`, `base-nova
  upm`; mais uma `base-nova gsv`, uma `base-nova upmv` e uma `base-nova dhs` (tempos não contam). Ver: quadro, `1% low`,
  `Back thread`; as linhas `Grouped storage` (pulados por draw e dispatch, motivos, diferenças 0) e `Uniform page memo`
  (traduções guardadas, buffers guardados, motivos, diferenças 0); `storage resolution hits` e `uniform binds` na linha
  `Native storage bindings`; no `dhs`, `Draw hand-off` (diferenças e as da captura) contra as 31 do `dhv`; imagem a olho.

### 32.208 Leitura de 32.206: `render_catch_ups` empata e sai, `keep` piora, `trap-early-check` dá 0, e o travamento ao fechar vira defeito a corrigir antes da promoção (planejador, 2026-11-25; logs `db5a540`, guardados em `docs/logs/2026-11-25-rcc-74e394f/`)

- **`render_catch_ups=cut`: empate** (34,15 contra 34,15 ms, dois pares, ruído 0,1 a 0,7). Os alcances em query e flush
  caem pela metade e a parada neles some, mas **a espera foi para a espera de ocioso** (0,6 → 10,5 ms/s): a trás
  espera a render no ponto de sincronia seguinte. **Retirar** (`AGENTS.md` 4.1), junto com a limpeza seguinte.
- **`uniform_stream_reuse=keep`: +1,6 ms** (35,8 contra 34,2, dois pares); `keep-verify` 0 diferenças. Continua fora.
- **`trap-early-check`: 0 leituras e 0 bytes diferentes** em 51 relatórios (~1.250 leituras conferidas/s). A
  conferência da promoção que faltava está feita.
- **Travamento ao fechar: duas vezes, ambas com armadilhas de leitura** (`nrte` em 32.195, `nrtec` aqui), entre ~20
  partidas com elas. No log, depois do `quit` e do fim do FrameStats, não sai mais nada (numa partida normal o relatório
  `[Health]` vem 1,2 s depois). **Hipótese:** uma thread do jogo presa esperando o tick de uma leitura de volta
  (`trap-async`/`trap-early`) que o desligamento nunca submete. Defeito a corrigir antes da promoção.
- **Próximo:** o codador corrige o travamento (achar quem espera no desligamento) e retira `render_catch_ups`; o
  testador roda os experimentos de 32.207 (`gsn`, `upm`, `dhs`).

### 32.209 Travamento ao fechar com `trap-early`: dois núcleos presos na espera da leitura de volta depois que a GPU saiu (testador, 2026-11-25; build `74e394fc`; log `175130`, dump no PC)

Reproduzido à mão pelo usuário (`trap-early-check`, fechado pelo menu, sem o servidor de depuração): o log para em
`Force stopping EmuThread` e no fim do FrameStats aos 95,9 s, a janela fica "não está respondendo". Minidump só com as
pilhas (`20261125-hang-trap-early-check-74e394f.dmp`, 2,6 MB, em `logs\` da instalação; não vai pelo `logs -Push`), lido
com o PDB do build por varredura da pilha (hipótese de grau médio: a varredura pode pegar quadros velhos).

- **Interface:** `MainWindow::closeEvent` → `OnExit` → `OnEmulationStopped` → `QThread::wait`.
- **`EmuControlThread`:** `EmuThread::run` → `Core::System::Impl::ShutdownMainProcess` → `KernelCore::SuspendEmulation` →
  `KThread::DummyThreadBeginWait`.
- **`CPUCore_2` e `CPUCore_3`:** `Memory::Impl::Read32` → `HandleRasterizerDownload` → `Tegra::GPU::OnCPURead` →
  `GPU::Impl::WaitForSyncOperation` → `Cnd_wait`, com `BufferCache::ReadTrapFlushArea` na pilha. Os outros quatro
  núcleos estão ociosos (`PhysicalCore::Idle`).
- **As threads `GPU` e `GPUBack` não existem mais no dump;** `GPURender` segue em `RenderThread::Channel<64>::Loop`,
  `GPUFencingThread` em `ReleaseThreadFunc`.
- **Hipótese:** no desligamento a thread da GPU sai antes; uma leitura do convidado parada na espera da operação de
  sincronia nunca é atendida e o `SuspendEmulation` espera por ela. Casa com as três ocorrências (32.195 `nrte`, 32.206
  e esta `trap-early-check`), todas com `trap-early`, e com ser raro (depende de um núcleo estar numa leitura armada
  na hora). O que derrubaria: um travamento igual sem `native_read_back` armando leituras.
- **Outro defeito, mais antigo: crash ao parar a emulação** (dumps do usuário em `crashdumps\` da instalação, 10 de 20
  a 23/11, builds `a9bcbbd`, `970b780`, `99a68c0`, `db835a3`, sem `trap-early`). Todos são `0xC0000005` na
  `EmuControlThread`, com `GPU`, `GPUBack`, `GPURender` e os `CPUCore` já saídos; 9 de 10 são **escrita** num endereço do
  heap (uso depois de liberar, hipótese), ~1,3 s depois do `Force stopping EmuThread` e da gravação do `qt-config.ini`.
  O ponto é o mesmo dentro de cada build: os 6 de `99a68c0` caem em `vibeden.exe+0xc1ee37`, com a pilha
  `+0xc1f6f5 +0xc1f68d +0xc1ea3b +0xc20406`; os de `db835a3` em `+0xc31b77`, os de `a9bcbbd` em `+0xc1bdd7` (mesmo
  formato de pilha); o de `970b780` é leitura em `+0xcb3e7e`. **Nomes** (o `99a68c0` recompilado na árvore Pai, PDB
  carregado à força; a imagem tem uma página a mais que a do dump, então os nomes são aproximados, mas a cadeia é
  coerente): a escrita cai em `Vulkan::Scheduler::InvalidateState`, vinda de `SubmitExecution` ← `Finish` ← `WaitWorker`
  ← `~RasterizerVulkan` ← `~RendererVulkan` ← destrutor do `GPU::Impl`. O `InvalidateState` de hoje ainda escreve em
  `state` e em `state_tracker.InvalidateCommandBufferState()`; hipótese: o destrutor do rasterizador espera o worker
  depois que algo que esse caminho toca já foi destruído.

### 32.210 Relato: o travamento ao fechar com armadilhas de leitura corrigido e `render_catch_ups` retirado (codador, 2026-11-25; `3924a50e..93721dd7`)

- **Quem espera quem (verificado no código; casa com o dump de 32.209):** `System::Impl::ShutdownMainProcess` chama
  `GPU::Impl::NotifyShutdown`, que junta a thread `GPU` (e com ela `GPUBack`, `GpuSplit::Stop`); os núcleos do jogo seguem
  rodando até `KernelCore::SuspendEmulation`, que gira (`while (!TryWait())`) até nenhum núcleo ter thread do processo
  corrente. Só a frente e a trás chamam `GPU::Impl::TickWork` (a `GPURender` só com draw emprestado, e não há quem
  empreste). Uma leitura armada (`OnCPURead`) que enfileirou a operação de sincronia depois do último `TickWork` ficava
  para sempre em `WaitForSyncOperation`, e o `SuspendEmulation` esperava por ela. As armadilhas só tornam o caminho
  frequente (dezenas a centenas de leituras/s com a operação); a corrida é a mesma em qualquer modo.
- **As outras esperas das leituras de volta (verificado):** `FinishRead` → `WaitForHostRead` espera um tick já entregue ao
  worker do scheduler (`SubmitForHostRead`; a entrada adiantada com tick aberto é submetida pela própria operação,
  `read_early_late_submits`), e o worker só sai no `gpu_core.reset()`, depois do `SuspendEmulation`: termina. O tratador
  de `core/memory.cpp` não espera mais nada.
- **Correção:** a fila foi para `video_core/sync_requests.h` (`SyncRequests`, puro); `NotifyShutdown` chama `Stop` depois
  da junção e serve uma vez. Depois do `Stop` um pedido cai sem rodar (destruído antes de quem espera voltar) e conta como
  completo; quem espera faz o próprio serviço pelo `ExclusiveServer` de sempre, então a ordem das conclusões fica a da fila e
  quem espera um pedido que outro servidor ainda roda não volta antes dele. **O que a leitura recebe:** a memória do jogo
  como está (pode ser mais velha que os bytes da GPU); a área volta como "preemptiva" e o núcleo a guarda; a sessão está
  acabando. Contado: `[SyncOps]` `LOG_WARNING` na primeira queda e o total (e quantas eram leituras) no `~Impl`.
- **Diagnóstico para o caso que isso não cobrir:** espera da operação de sincronia acima de 2 s loga uma vez por espera
  (thread, fence, servido até, enfileirado até, se a GPU parou); `WaitForHostRead` acima de 2 s loga thread e ticks
  (`[ReadBack]`; só com semáforo de timeline; sem ele espera como antes). Custo: a espera da operação usa `wait_until` em
  vez de `wait` (só quando ela não terminou); a do host chama `WaitFor` com prazo em vez de `Wait`.
- **Retirada de `render_catch_ups` (32.208):** foram a política (índice 46; `grouped_storage` e `uniform_page_memo` descem
  para 46 e 47), `render_catch_ups.h`, o teste, os mutantes, a linha `Render catch-ups`, os sítios de `Query`,
  `QueryAtDevice` e `FlushRegion`, o `release_cut_scope` em `RasterizerVulkan::SignalFence`, `QueryCacheBase::WordHeldByOtherCounter`
  (sem outro uso), os perfis `rcc` e `rccv` e a linha de `env-switches.md`. Ficou de propósito: nada.
- **Retirada:** "`render_catch_ups=cut` tira a espera da trás pela render" (32.204) caiu: a espera foi para a espera de
  ocioso (32.206), empate.

```text
Item: travamento ao fechar (32.208, 32.209) e retirada de render_catch_ups (32.204). Commits: `3924a50e..93721dd7` (4 commits) e o deste relato.
Harnesses: frame-stats-harness: 561 casos / 1.357.102 asserções antes da retirada e 552 / 1.357.006 depois, -O2,
  TSan e ASan+UBSan ([sync-requests]: 7 casos / 48 asserções); policy-harness: 135 casos / 2.735 asserções, -O2 e
  ASan+UBSan, mais os isolados; back-stats-harness: 48 casos / 1.279 asserções.
Mutações: 12 de 12 derrubadas por asserção (sync-requests-mutants.py; uma espera que não termina falha pelo prazo do
  teste); controle 0 de 7. Os mutantes de política não rodaram: nenhum cobre os índices que desceram.
msvc-check: base `9b827f3f`: 13 arquivos verificados, 0 achados.
Não compilou na nuvem: `gpu.cpp`, `vk_master_semaphore.cpp`, `vk_buffer_cache.cpp`, `vk_rasterizer.cpp`,
  `back_thread_stats.cpp`, `query_cache_base.h` (só o msvc-check).
Só o Windows confirma: o fechamento com `trap-early`/`trap-early-check` termina; FE e Ocarina sem mudança.
Custo esperado: nenhum caminho quente novo; a espera da operação de sincronia ganha um prazo de 2 s (`wait_until`).
Lacunas locais decididas: a leitura abandonada lê a memória como está (não há quem baixe); pedidos depois do `Stop` entram
  na fila e caem pelo próprio waiter (um caminho só).
Parei por: fim da entrega.
```

- **Rodada do Windows:** fechar pelo `quit` do servidor de depuração e pelo menu, com `base-nova` (`trap-early`) e
  `nrtec`, ao menos 30 partidas com armadilhas (taxa vista ~1 em 10; 30 sem travar dá ~96% de chance de ter pegado uma
  ocorrência com a taxa antiga). Procurar `[SyncOps]` no log: a primeira queda e o total mostram que o caminho correu; um
  `[SyncOps] ... has waited` ou `[ReadBack] ... has waited 2 s` num travamento diz quem espera. O `[Health]` sai depois do
  `quit`.

### 32.211 Rodada do Windows de 32.207: `upm` 31,8 ms e `gsn` 33,2 contra `base-nova` 32,1; `gsv` e `upmv` em 0, `dhs` com 44 diferenças, todas da captura (testador, 2026-11-25; build `f66ae7fa`, antes da correção de 32.210; logs `dcc2347`, num zip: `2026-11-25/vibeden-logs-20261125-183355.zip`)

Ocarina embaixo da sacada, nove `medio` na mesma sessão, pela rota (`7fa73bf5`), nenhum comando dentro da janela.
Janela de 30 s, de 5 a 35 s depois do `wait_stable` (do `quit` menos 36 ao `quit` menos 6); linhas, média das 7 ou 8
da janela. Imagem a olho no print da cena: igual em todas. Nenhuma travou ao fechar.

| Partida | Log | Quadro | `1% low` | `>40 ms/min` | Draws/quadro |
| --- | --- | --- | --- | --- | --- |
| `base-nova` (1) | `180251` | 31,9 ms | 25,6 | 4 | 23 |
| `base-nova gsn` (1) | `181328` | 34,2 ms | 24,5 | 12 | 19 |
| `base-nova upm` (1) | `181514` | 32,2 ms | 25,2 | 6 | 21 |
| `base-nova` (2) | `181658` | 32,3 ms | 18,2 | 10 | 22 |
| `base-nova gsn` (2) | `181842` | 32,2 ms | 25,4 | 6 | 18 |
| `base-nova upm` (2) | `182035` | 31,3 ms | 25,6 | 6 | 22 |
| `base-nova gsv` (não conta) | `182219` | 32,7 ms | 19,5 | 8 | 25 |
| `base-nova upmv` (não conta) | `182404` | 33,7 ms | 8,7 | 70 | 26 |
| `base-nova dhs` (não conta) | `182548` | 33,8 ms | 23,1 | 16 | 19 |

- **Médias:** `base-nova` 32,1 ms (ruído 0,4), `gsn` 33,2 ms (ruído 2,0), `upm` 31,8 ms (ruído 0,9). Nenhuma diferença
  passa do ruído das duas partidas de cada braço.
- **`Grouped storage` (`gsn` 1 e 2):** preparação pulada em 52,7 e 56,6 mil draws/s e 1,66 e 1,59 mil dispatches/s;
  preparados 29,9 e 31,8 mil/s, quase todos por `GPU overlap` (29,8 e 31,8 mil/s), `too many` 29 e 31/s, os outros
  motivos 0/s; contiguidade guardada 407 e 435 mil/s, varrida 26,9 e 28,6 mil/s. Em `Native storage bindings`,
  `storage resolution hits` 156 e 166 (`misses` 11,1 e 11,5); no `base-nova` e no `upm`, 0 e 0.
- **`Uniform page memo` (`upm` 1 e 2):** traduções da página guardadas 77,9 e 79,4 mil/s, varridas 197 e 202 mil/s
  (`mapping change overlapped` 72 e 65/s); buffers guardados 90,3 e 91,6 mil/s; deixados ao `FindBuffer`: `no record` 95
  e 98 mil/s, `out of bounds` 89 e 92 mil/s, `epoch moved` 33 e 30/s, os outros 0/s.
- **`gsv`:** comparados 237 mil/s, `not compared (a buffer was deleted)` 3,5/s, `mismatches` 0 em todas as 36 linhas da
  sessão. **`upmv`:** comparados 151 mil/s, `mismatches` 0 nas 36 linhas.
- **`dhs` (a varredura contra ela mesma):** 44 diferenças até o `quit` (92,6 s), **todas na captura dos handles**
  (`in the handle capture` igual ao total em toda linha): 10 aos 49,6 s (o load), 26 aos 53,6, depois ~1 a cada 4 a
  8 s com a cena parada. Mesmo ritmo das 31 do `dhv` de 32.195; pacotes comparados 202 mil/s.
- **Travamento na abertura (outro defeito, uma vez):** a primeira tentativa do `gsn` (log `181133`, sem `quit`) parou aos
  1,15 s do log, no carregador, com a janela sem responder. Minidump das pilhas (`20261125-hang-boot-gsn-f66ae7f.dmp` em
  `logs\` da instalação): a thread principal em `System::Impl::Initialize` → `CoreTiming::Initialize` →
  `CoreTiming::Reset` → `std::thread::join` da `HostTiming`; a `HostTiming` em `Cnd_wait` dentro do laço iniciado pelo
  `Initialize`, com `KernelCore::RegisterHostThread` na pilha. Hipótese: corrida entre o `Reset` e o começo da thread
  de tempo. Encerrado à força; o `gsn` foi repetido (`181328`).

### 32.212 Leitura de 32.211: `gsn` e `upm` sem ganho, o `verify` do `draw_handoff` era a leitura dupla, e dois defeitos de vida da sessão a corrigir (planejador, 2026-11-25; logs `dcc2347`)

- **`grouped_storage=needed` e `uniform_page_memo=on`: sem ganho** (33,2 e 31,8 contra 32,1 ms, dentro do ruído de
  dois pares). Os `verify` dão 0. **Retirar os dois** (`AGENTS.md` 4.1): o grosso do lado de buffers do draw é a cópia
  do stream de uniformes e o bind de storage e geometria, que estes cortes não tocavam (estimativa de 32.207).
- **`draw_handoff`: o `verify-self` (varredura contra ela mesma) dá 44 diferenças, todas na captura**, no mesmo ritmo
  das 31 do `verify`: a captura lê a memória do jogo duas vezes, e a tabela muda entre as leituras. **O `lean` está
  limpo.** Falta medir o ganho com dois pares (32.195 tinha um par só, −1,0 ms).
- **Defeitos de vida da sessão, os dois a corrigir antes da promoção:**
  - **crash ao parar a emulação** (dumps de quatro builds, sem armadilhas): escrita em `Vulkan::Scheduler::InvalidateState`
    vindo de `SubmitExecution` ← `Finish` ← `WaitWorker` ← `~RasterizerVulkan` ← `~RendererVulkan` ← `~GPU::Impl`
    (32.209, nomes aproximados); hipótese: o destrutor do rasterizador espera o worker depois de destruir algo que esse
    caminho toca;
  - **travamento na abertura** (uma vez): a thread principal em `CoreTiming::Reset` → `join` da `HostTiming`, que espera
    dentro do laço que o `Initialize` acabou de iniciar. Hipótese: corrida entre o `Reset` e o começo da thread de tempo.

### 32.213 Relato: o crash ao parar e o travamento na abertura corrigidos, `grouped_storage` e `uniform_page_memo` retirados (codador, 2026-11-25; `7b0f58e3..08af7966`)

- **Crash ao parar (32.209), causa (verificado no código, `gpu.cpp` `GPU::Impl`):** os membros morrem na ordem inversa
  da declaração, e `channels` (e o `Tegra::Control::Scheduler`, `shader_notify`, `sync_ops`, `cpu_context`) vêm depois de
  `renderer`: morriam antes dele. O `~RasterizerVulkan` faz o último `Scheduler::Finish` → `SubmitExecution` →
  `InvalidateState` → `StateTracker::InvalidateCommandBufferState`, que escreve em `*flags`: os flags sujos do
  `Maxwell3D` do canal ligado (`ChannelState::payload`, no heap pelo `make_shared` de `CreateChannel`; com
  `render_thread=on`, os do motor da vista, que é do rasterizador e está vivo). As outras referências ao canal
  (`nvhost_gpu`, pelo módulo do `nvdrv`) já saíram em `KernelCore::CloseServices` e `services.reset()`, antes do
  `gpu_core.reset()` (verificado para o `nvdrv`; não varri todo dono possível). O `Scheduler` e o `StateTracker` são do
  `RendererVulkan`, declarados antes do rasterizador: vivos. Que esta é a escrita dos dumps é hipótese de grau alto (casa
  com a pilha, com ser escrita no heap e com ser o mesmo ponto em cada build; os nomes vêm de um PDB aproximado). Os
  workers do cache de pipelines também avisam `shader_notify` (`GraphicsPipeline`), que morria antes deles.
- **Correção:** o `~Impl` destrói o renderer primeiro (no lugar, sem anular o ponteiro antes, como o destrutor do membro
  fazia). A frente (`src/yuzu/`) não entra: o que ela faz é só esperar a `EmuControlThread`.
- **O que segue fora (sem caso visto):** o `host1x` guarda o ponteiro do rasterizador e morre depois do `gpu_core`; o
  `gpu_memory` do rasterizador aponta para o `MemoryManager` do espaço de endereço, que pode sair com os serviços. Nenhum
  dos dois está no caminho do `Finish`.
- **Travamento na abertura (32.211), causa (verificado no código, `core_timing.cpp` `CoreTiming::Reset`):** o `Reset`
  acordava os eventos (`pause_event.Set`, `event.Set`) antes do `request_stop`. A `HostTiming` parada em
  `pause_event.Wait` (o `Common::Event` é de auto-reset) podia acordar, ver o token sem parada, consumir o sinal e voltar a
  esperar sem ninguém para acordá-la; o `join` não voltava. Com o `Initialize` chamando `Reset` de uma thread iniciada há
  pouco (a pilha com `RegisterHostThread`), basta ela chegar à espera antes do `request_stop`. Que esta foi a ocorrência é
  hipótese (uma ocorrência, só as pilhas).
- **Correção:** `core/timing_thread_stop.h` (`StopAndJoin`, puro): pede a parada, depois acorda, depois junta. O teste
  força a ordem ruim (o `Set` só volta depois de a thread acordar e voltar a esperar) e falha por asserção com a ordem
  antiga (mutante `wake-before-stop`).
- **Retirada (32.212):** foram as políticas `grouped_storage` e `uniform_page_memo` (índices 46 e 47; `inline_upload_runs`
  volta a ser a última, 45), `buffer_cache/grouped_storage_gate.h` e `buffer_cache/uniform_page_memo.h`, os testes, os
  mutantes, as duas linhas do relatório e os contadores, os sítios do `buffer_cache.h` e do `buffer_cache_base.h`,
  `MemoryManager::TranslationGrainBits` (sem outro uso), o campo do substituto do `storage-cache-harness`, os perfis `gsn`,
  `gsv`, `upm` e `upmv`, as linhas de `env-switches.md`, `code-index.md` e `tools/README.md`. Os arquivos de código
  voltaram ao que eram antes de `ddfea7a3` (conferido com `git diff ddfea7a3^`: só fica a retirada de `render_catch_ups`).
  Ficou de propósito: `draw_handoff` e o `verify-self`.

```text
Item: crash ao parar (32.209), travamento na abertura (32.211), retirada de gsn e upm (32.212). Commits: `7b0f58e3..08af7966` (4 commits) e o deste relato.
Harnesses: frame-stats-harness: 547 casos / 1.356.909 asserções, -O2, TSan e ASan+UBSan ([timing-thread-stop]: 4 casos
  / 10 asserções; os de grouped_storage_gate e uniform_page_memo saíram); policy-harness: 133 casos / 2.668 asserções, -O2 e
  ASan+UBSan, ordem declarada e sementes 11 e 12, mais os isolados; back-stats-harness: 48 casos / 1.279 asserções.
  storage-cache-harness não compila, já na base `7b0f58e3` (21 erros lá, 14 aqui: `recipes.h` extraído do `buffer_cache.h`
  sem `read_traps_policy`, `ReadTrapsActive`, `NoteGuestWrite` no substituto); fora deste item.
Mutações: 3 de 3 derrubadas por asserção (timing-thread-stop-mutants.py); controle 0 de 4. Os mutantes de política não
  rodaram: nenhum cobre os índices que saíram.
msvc-check: base `7b0f58e3`: 11 arquivos verificados, 0 achados.
Não compilou na nuvem: `gpu.cpp`, `core_timing.cpp`, `buffer_cache.h` (templates), `back_thread_stats.cpp` fora do
  back-stats-harness (só o msvc-check).
Só o Windows confirma: parar a emulação não cai; a abertura não trava; FE e Ocarina sem mudança.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (a retirada volta ao caminho padrão de antes).
Lacunas locais decididas: o teste do `StopAndJoin` mora no frame-stats-harness (como o `commit_wait`); thread não juntável
  não recebe `Set` (antes recebia, sem efeito: não havia quem esperasse).
Parei por: fim da entrega.
```

- **Rodada do Windows:** parar a emulação pelo menu e pelo `quit` do servidor de depuração ao menos 20 vezes, com e sem
  `render_thread=on` (a taxa antiga não foi contada: 10 dumps em quatro builds, de 20 a 23/11; com 1 em 10, 20 paradas
  sem crash dariam ~88% de chance de ter visto uma); nenhum dump novo em `crashdumps\`. A abertura: o travamento foi 1 em dezenas
  de partidas; conta-se como corrigido só pela ausência ao longo das rodadas seguintes (cada `vibeden.ps1` abre várias),
  sem rodada própria. Um travamento novo na abertura com a mesma pilha derruba a causa.

### 32.214 Rodada do Windows de 32.212: `dhl` 35,9 ms contra `base-nova` 35,2, dentro do ruído; 5 fechamentos limpos, a contagem de 30 suspensa (testador, 2026-11-25; build `5e4342c5`, com a correção de 32.210 e sem as de 32.213; logs `d0f87cf`, num zip: `2026-11-25/vibeden-logs-20261125-191508.zip`)

Ocarina embaixo da sacada, quatro `medio` alternadas na mesma sessão, pela rota (`7fa73bf5`), nenhum comando dentro da
janela. Janela de 30 s, de 5 a 35 s depois do `wait_stable` (do `quit` menos 36 ao `quit` menos 6). Imagem a olho no
print da cena: igual nas quatro.

| Partida | Log | Quadro | `1% low` | `>40 ms/min` | Draws/quadro |
| --- | --- | --- | --- | --- | --- |
| `base-nova` (1) | `190104` | 35,5 ms | 21,1 | 122 | 25 |
| `base-nova dhl` (1) | `190252` | 36,2 ms | 22,3 | 128 | 19 |
| `base-nova` (2) | `190442` | 34,8 ms | 23,7 | 42 | 19 |
| `base-nova dhl` (2) | `190628` | 35,5 ms | 21,4 | 112 | 18 |

- **Médias:** `base-nova` 35,2 ms (ruído 0,7), `dhl` 35,9 ms (ruído 0,7): o `dhl` não passa do ruído.
- **O `base-nova` desta sessão (35,2) está 3 ms acima do de 32.211 (32,1), no mesmo dia;** a rota e a janela são as
  mesmas. Não comparar em absoluto entre as duas sessões.
- **Fechamentos:** 5 limpos com `base-nova`, todos com o bloco `[Health]` depois do `quit`, sem `[SyncOps]` nem
  `[ReadBack] ... has waited`: os 4 acima pelo `quit` da rota e um quinto (`191345`) em que o `Stop` do menu foi acionado
  e a confirmação ficou aberta, fechado depois pelo `quit` (conta como `quit`). **A contagem de 30 (metade pelo menu)
  foi suspensa pelo usuário** ("se travar de novo a gente vê"): o agente não alcança o `Yes` da confirmação do `Stop`
  (a automação de interface acha o item `Stop` do menu, mas não os botões do diálogo, e as teclas não chegam nele).
