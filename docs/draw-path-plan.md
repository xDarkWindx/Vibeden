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
| SP | pipeline sem parada global e Trás mais leve | Base nova com `inline_upload_runs=run`: 34,1 ms no Ocarina (32.201); promoção desenhada (onze políticas, `idle` só com armadilhas ativas no canal), **aguarda revisão do diff e a regra do `idle` em código**. Próximo corte da trás: alcances da render por query (1.535/s) e flush de memória (607/s) | 32.190 a 32.201; `critical-path-study.md` 8 |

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

### 32.194 Rodada do Windows de 32.190: `nrte` contra o controle em quatro jogos, e a captura de CPU (testador, 2026-11-25; build `d08ba6e2`, `Release`; logs `5d6f0b5`)

Pelo DS-2. Ocarina embaixo da sacada, duas partidas por braço, alternadas; FE na praça, Bananza na caverna (File 2) e
Pokopia no começo do save, uma por braço. Janela de 30 s: no Ocarina, de 5 a 35 s depois do `wait_stable` (do `quit`
menos 56 ao `quit` menos 26); nos outros, do `quit` menos 45 ao `quit` menos 15. Linhas de leitura: média das 7 ou 8 da
janela. Imagem a olho no print da cena: igual entre os braços nos quatro jogos (sem print no relato).

| Jogo, braço | Quadro | `1% low` | `>40 ms/min` | Draws/quadro | `Finish` da trás |
| --- | --- | --- | --- | --- | --- |
| Ocarina, controle (1) | 42,4 ms | 19,6 | 1222 | 25 | 0,6/s |
| Ocarina, `nrte` (1) | 33,9 ms | 22,1 | 76 | 21 | 0/s |
| Ocarina, controle (2) | 40,7 ms | 20,3 | 868 | 22 | 1,6/s |
| Ocarina, `nrte` (2) | 34,2 ms | 23,8 | 34 | 19 | 0/s |
| FE, controle | 44,2 ms | 15,4 | 886 | 13 | 22,6/s |
| FE, `nrte` | 39,2 ms | 20,8 | 696 | 10 | 25,4/s |
| Bananza, controle | 34,1 ms | 25,5 | 4 | 29 | 464/s |
| Bananza, `nrte` | 35,6 ms | 25,4 | 6 | 30 | 533/s |
| Pokopia, controle | 16,7 ms | 46,5 | 0 | 55 | 0/s |
| Pokopia, `nrte` | 16,7 ms | 47,2 | 0 | 47 | 0/s |

- **Ruído do Ocarina, entre as duas partidas do mesmo braço:** controle 1,7 ms (42,4 e 40,7), `nrte` 0,3 ms (33,9 e
  34,2). Médias: controle 41,5 ms, `nrte` 34,1.
- **`Read back` (`outside the address space`):** 0/s em todas as partidas `nrte`. Leituras que esperaram: Ocarina 75 e
  89/s, 3,4 ms cada; FE 23,6/s, 2,9 ms; Bananza 0,1/s; Pokopia 0/s.
- **`Read back wait`, por leitura que esperou:** Ocarina fila 2,54 e 2,57 ms, operação 0,06, GPU do host 0,83 e 0,78,
  0 `Finish`; FE fila 0,03 ms, operação 0,09, GPU do host 2,82, 0 `Finish`, 2,3 cópias cada.
- **`Read back early`:** Ocarina 1.880 e 1.650 cópias/s, 119 e 117 MiB/s, 0 caídas pelo teto, servidas por bytes
  pousados antes 1.740/s, por cópia em voo 49 e 57/s, perdidas 0,25 e 0,38/s, pico de staging 4,1 MiB em 56 e 50
  entradas. **FE: 1.630 cópias/s, 3,5 MiB/s, 124/s caídas pelo teto (0,58 MiB/s), pico de 64 entradas (o teto de
  entradas), perdidas 23,6/s** contra 15,8/s servidas por bytes pousados antes e 9,9/s na leitura. Bananza: 322/s,
  18,1 MiB/s, 0 caídas, 304/s pousadas antes. Pokopia: 60/s, 0 MiB/s.
- **Captura de CPU do `nrte` no Ocarina:** `20261125-oot-nrte-cpu-d08ba6e.json` nos logs (Visual Studio CPU Usage,
  `CpuUsageHigh`, 3,9 s, 111.901 amostras, PDB deste build, sem avisos). Ela vem de uma quinta partida `nrte` só para
  ela (log `135236`), feita ~5 s depois do `wait_stable`; essa partida não entra na tabela.
- **Ressalvas:** uma partida por braço fora do Ocarina. Os controles do FE, do Bananza e do Pokopia foram dirigidos à
  mão (status e prints antes da janela; no do Bananza, um arquivo foi escrito no começo da janela); os `nrte`, pelas
  rotas novas. Draws por quadro diferem entre braços. Logs fora da tabela: `132650` (FE, caiu na apresentação do
  título), `133309` (Bananza pelo `.nsp` base: `IGraphicsSupervisor command 4` não implementado e `Userspace PANIC` aos
  2,2 s), `134005` (Bananza `nrte`, rota parada no título). `Userspace PANIC` também aparece em todas as partidas do
  Ocarina aos ~57 s, durante o load do save (já nas rodadas de 32.186 e 32.189; o jogo segue), e nas outras no `quit`.

### 32.195 Rodada do Windows de 32.193: `dhl` 35,0 ms contra `nrte` 36,0; o `dhv` acusa 31 diferenças (testador, 2026-11-25; build `b926b3c6`, `Release`; logs `3c2c160`)

Ocarina embaixo da sacada, uma `medio` por braço, mesma sessão, pelo DS-2 (rota de `9c55eaac`: 28 s e 60 s parado).
Janela de 30 s, de 5 a 35 s depois do `wait_stable` (do `quit` menos 56 ao `quit` menos 26); linhas de leitura, média
das 7 ou 8 da janela. Imagem a olho no print da cena: igual nos três braços.

| Braço (`pin combo ind sl134 qmdi idle nrte` +) | Quadro | `1% low` | `>40 ms/min` | Draws/quadro | Trás ocupada | `Threads:` trás / render / frente (+giro) |
| --- | --- | --- | --- | --- | --- | --- |
| nada (controle) | 36,0 ms | 22,8 | 54 | 26 | 92,1% | 80,0 (+9,2) / 36,0 (+32,5) / 43,0 (+17,4) |
| `dhl` | 35,0 ms | 23,5 | 28 | 23 | 90,6% | 77,9 (+9,5) / 36,0 (+32,5) / 44,1 (+17,7) |
| `dhv` (o tempo não conta) | 37,5 ms | 21,2 | 128 | 22 | 93,6% | 81,9 (+8,3) / 33,1 (+35,2) / 40,7 (+18,1) |

- **`dhv`: as diferenças não ficaram em 0.** A linha `Draw hand-off` chega a `31 so far` no `quit`: 1 no load (63 s
  do log), 14 entre 63 e 67 s (o começo da cena) e depois 1 a cada 4 a 8 s com a cena parada (0,125/s na janela). Pacotes
  comparados 223 mil/s. O log não diz quais campos diferem.
- **`Draw hand-off` do `dhl`, na janela:** atualizações de view 162 mil/s; por atualização, 1,5 bindings comparados (a
  varredura compara 160) e 274 B de estado; estágios pulados na captura 4,2 por draw; estágios varridos inteiros 405/s;
  `bound engine changed`, `not noted yet` e `bind outside the table` em 0/s.
- **Leitura de volta (`nrte` em todos):** `outside the address space` 0/s nos três; leituras que esperaram 95, 115 e
  66/s, de 3,5, 2,8 e 3,1 ms; `Finish` da trás 0, 0 e 0,15/s; cópias adiantadas sem queda pelo teto.
- **Captura de CPU, `nrte` e `dhl`** (`20261125-oot-nrte-cpu-b926b3c.json` e `...-dhl-...` nos logs; VS CPU Usage
  `CpuUsageHigh`, 3,9 s cada, sem avisos, partidas à parte, ~5 s depois do `wait_stable`). Na árvore da thread `GPUBack`:
  `TryPostDraw` inclusivo 37,7% e 37,0%; `CaptureHandles` 4,6% e 4,4%; `RenderViewState::Fill` 3,4% + 1,2% (dois
  caminhos) e 2,4% (um). `TryPostDraw` inclusivo no processo: 4,66% e 4,57%. Thread `GPUBack` a 89,0% e 88,5% de um núcleo.
- **Ressalvas:** uma partida por braço; draws por quadro diferem (26, 23, 22). **A partida do `nrte` travou ao fechar:**
  o `quit` chegou (`Force stopping EmuThread` duas vezes, a primeira antes da linha do `quit`), o FrameStats fechou aos
  128,5 s e o processo parou de responder (encerrado à força; a janela medida vem antes). Nas 7 partidas `nrte` de
  `d08ba6e2` isso não aconteceu. A primeira tentativa de `dhl` e `dhv` rodou com o `nrte` ainda aberto e foi descartada
  (sem log). O log da partida de captura do `nrte` se perdeu numa interrupção; o da `dhl` é o `143602`. O `144041` é um
  teste da rota encurtada que parou na lista de saves.

### 32.196 Leitura de 32.194 e 32.195: a base nova se sustenta no Ocarina e no FE, falta o par do Bananza; `dhl` sem ganho demonstrado e o `verify` acusa a captura lida duas vezes (planejador, 2026-11-25; logs `5d6f0b5` e `3c2c160`; guardados em `docs/logs/2026-11-25-promocao-d08ba6e/` e `docs/logs/2026-11-25-dhl-b926b3c/`)

- **Promoção da base nova, `pin combo ind sl134 qmdi idle nrte` (32.194):**
  - **Ocarina, duas partidas por braço:** 41,5 contra 34,1 ms (−7,4 ms, −18%); ruído entre partidas do mesmo braço 1,7 ms
    no controle e 0,3 no `nrte`. **Passa.**
  - **FE, uma por braço:** 44,2 contra 39,2 ms (−5,0 ms); imagem igual. Ganho maior que o ruído do Ocarina.
  - **Pokopia:** 16,7 ms nos dois (preso a 60 FPS); imagem igual. Sem custo visível.
  - **Bananza, uma por braço: 34,1 contra 35,6 ms (+1,5 ms, +4,4%)**, acima dos 3% do orçamento (`AGENTS.md` 4), mas o
    controle foi dirigido à mão (um arquivo escrito no começo da janela) e é uma partida só. **Falta um par alternado
    no Bananza antes de promover.**
  - Cópias adiantadas no FE batem no teto de 64 entradas (124/s caídas, 23,6/s leituras perdidas): o teto é por quadro e
    o FE tem muitas faixas pequenas; ajuste depois da promoção.
- **`draw_handoff=lean` (32.195): sem ganho demonstrado.** 35,0 contra 36,0 ms numa partida por braço, dentro do ruído
  entre partidas (1,7 ms). Não sai do `dev` ainda: o corte é pequeno por desenho (32.193 estimava 0,5 a 0,9 ms).
- **O `verify` acusa 31 diferenças, todas na captura de handles e simétricas:** nas 16 logadas, ora a captura `lean` dá
  certo e a `walk` desiste com `HandleTables` (motivo 10), ora o contrário, sempre com a de `walk` postada. Hipótese: a
  captura lê a memória do jogo duas vezes no `verify` (interferência declarada em 32.193) e a tabela de handles muda entre
  as leituras. Derruba: um controle do `verify` que compara `walk` com `walk` sem diferenças.
- **Captura de CPU do `nrte` (`anexo-perfil-cpu-nrte-b926b3c.json.gz`), % da thread de trás:** o draw 39,4%
  (`ConfigureSplitImpl` dos buffers 20,5; captura de handles 4,6; `Fill` 3,4; busca do pipeline 2,1; `TryPostDraw`
  próprio 1,9); **o upload inline 9,9%** (`AccelerateInlineToMemory`: próprio 0,9, `InlineMemoryImplementation` 2,7,
  `CatchUpRender` 1,5, trava 2); compute 7,4%; métodos 3D fora do draw ~8%. **Com a trás a ~89% de um núcleo, o upload
  inline é ~3 ms por quadro e não aparece na trás do Fritchii:** é o próximo corte, à frente do resto da entrega do draw.
- **Travamento ao fechar** numa partida `nrte` de `b926b3c6` (o processo parou de responder depois do `quit`), contra
  nenhum em 7 de `d08ba6e2`: anotado, sem causa; repetir antes de culpar o `nrte`.

### 32.197 Rodada do Windows de 32.196: o par do Bananza, `nrte` 35,9 ms contra o controle 38,9 (testador, 2026-11-25; build `b926b3c6`, `Release`; logs `5bf5c44`)

Bananza na caverna (File 2), quatro `medio` alternadas na mesma sessão, todas pela rota (`7fa73bf5`: 40 s parado),
nenhum comando dentro da janela. Janela de 30 s, de 5 a 35 s depois do `wait_stable` (do `quit` menos 36 ao `quit`
menos 6); linhas, média das 7 da janela. Imagem a olho no print da cena: igual nos quatro. As quatro fecharam sem travar.

| Partida | Quadro | `1% low` | `>40 ms/min` | Draws/quadro | Trás ocupada | `Finish` da trás |
| --- | --- | --- | --- | --- | --- | --- |
| controle `combo-sl qmdi` (1) | 38,9 ms | 22,7 | 182 | 30 | 80,7% | 489/s |
| `pin combo ind sl134 qmdi idle nrte` (1) | 34,1 ms | 23,3 | 22 | 29 | 84,1% | 445/s |
| controle (2) | 38,9 ms | 23,2 | 172 | 31 | 79,5% | 488/s |
| `nrte` (2) | 37,6 ms | 23,9 | 140 | 31 | 81,2% | 471/s |

- **Médias:** controle 38,9 ms (as duas iguais), `nrte` 35,9 ms (34,1 e 37,6: ruído de 3,5 ms entre as duas).
- **Leitura de volta (`nrte`):** `outside the address space` 0/s; leituras que esperaram 0,6 e 0,7/s, de 0,36 e 0,24
  ms; cópias adiantadas 336 e 304/s (17,1 e 15,7 MiB/s), 0 caídas pelo teto, 306 e 278/s servidas por bytes pousados
  antes, perdidas 0,43/s.
- **Ressalvas:** o `Finish` da trás fica perto de 470/s nos dois braços (não é da leitura de volta: as leituras que
  esperam são menos de 1/s). Em 32.194 o controle foi dirigido à mão e deu 34,1 ms; aqui, pela rota, 38,9 nas duas.

### 32.198 Leitura de 32.197 e o que falta para a base nova virar padrão (planejador, 2026-11-25; logs `5bf5c44`, guardados em `docs/logs/2026-11-25-bananza-b926b3c/`)

- **Bananza, dois pares pela rota:** controle 38,9 e 38,9 ms, `nrte` 34,1 e 37,6 (média 35,9): **−3,0 ms, sem regressão**;
  imagem igual, as quatro fecharam sem travar. O +1,5 ms de 32.194 vinha do controle dirigido à mão (34,1 ali, 38,9 aqui).
- **A medida da promoção está completa:** Ocarina −7,4 ms, FE −5,0, Bananza −3,0, Pokopia igual (preso a 60 FPS),
  imagem igual nos quatro.
- **O que falta (`AGENTS.md` 4.1, promoção):** a base é a soma de dez políticas fora do padrão (`gpu_thread_placement=pin`,
  `render_thread=on`, `macro_query_reads=stale`, `gpu_written_lists=indirect`, `front_wake=event`, `acquire_equal=latched`,
  `front_release_notes=all`, `qmd_read=inline`, `native_acquire_fences=idle`, `native_read_back=trap-early`). Desenho curto
  por política (o que fica, o que é relaxado e declarado, o que a derruba), revisão do diff das que nunca passaram pelo
  revisor, e a regra de que `idle` só vale com as armadilhas de leitura ativas no canal (sem elas, título de Switch 1
  perderia o dado que a espera entregava, como em V1.5). Nenhum jogo de Switch 1 foi medido.
- **Meta de jogabilidade:** 34,1 ms dá 29,3 FPS de média e `1% low` ~23: perto do ideal de 30, sem cumprir; o
  trabalho da trás continua o limite.

### 32.199 Relato: as palavras de upload das macros de compute gravadas em sequência (`inline_upload_runs=run`) (codador, 2026-11-25; `9ac7a541..af0e4e72`)

Experimento (`AGENTS.md` 4.1), **entregue, desligado por padrão** (`word`); pedido de 32.196 e 32.198. Política, modos e
linha: `env-switches.md`; perfil `iur`.

```text
Item: upload inline fora da trás (32.196, 32.198). Commits: `9ac7a541..af0e4e72` (3 commits) e o deste relato.
Harnesses: policy-harness: 132 casos / 2.639 asserções, -O2 e ASan+UBSan, ordem declarada e sementes, mais os processos
  isolados; frame-stats-harness: 536 casos / 1.356.843 asserções, -O2, TSan e ASan+UBSan; back-stats-harness: 47 casos / 1.273 asserções;
  command-list-harness: 16 casos / 161 asserções e 2 casos / 24 asserções (`[fences-idle]`), três ordens.
Mutações: 33 de 33 derrubadas por asserção (`inline-upload-runs-mutants.py`, `inline_upload_runs.h`); controle 0 de 6 casos.
msvc-check: `96a71004`, 9 arquivos: 9 conferidos, 0 parciais, 0 achados.
Não compilou na nuvem: `gpu_split.cpp` só nos fakes do command-list-harness; `engine_upload.cpp`, `kepler_compute.h`,
  `vk_rasterizer.cpp`, `back_thread_stats.cpp` só a sintaxe do msvc-check (o back-stats-harness compila o último).
Só o Windows confirma: o mecanismo inteiro, o tamanho das sequências no Ocarina, a imagem e o ganho na trás.
Custo esperado: desligado, um teste de bool por entrada do anel (o `next` nulo) e um por escrita de macro; ligado, abaixo.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **De onde vem o custo (captura de 32.196, `GPUBack`):** os 9,86% de `AccelerateInlineToMemory` vêm todos de
  `Upload::State::ProcessData` chamado por `KeplerCompute::CallMethod` dentro de `GpuSplit::Execute` (entradas de um
  método só). No XP-3 do mesmo log são ~284 mil uploads/s (225 mil sem alcance da render, 59,5 mil com) para ~9,2 mil
  QMDs/s: **~30 uploads por dispatch**. Com a trás dividida, a frente roda a macro e manda cada palavra que ela escreve
  na porta `data_upload` como uma entrada (`GpuSplit::MacroWrite`); a trás a chama como final e o upload que grava à
  medida (`Upload::State::DefersPartialFlush`) grava 4 bytes por chamada.
- **O que a referência faz (Fritchii `c36d853`, a cópia local está em `fritchii-v6`, não em `origin/main`):** junta as
  palavras na frente (`MacroWords`, `EXP124=1` por padrão; "Market 56,2 → 58,4 fps, a zona de métodos da trás −11
  ms/s"): uma entrada leva as palavras de uma macro, `KeplerCompute::CallMacroWords` chama só a última como final e
  `AccelerateInlineWords` grava um pedaço por página de 4 KiB **só quando a página nunca foi escrita pela GPU**
  (`InlineSkipsCaches`, sem a trava do buffer cache); no resto, palavra a palavra como antes. Com `FRITCHII_ONEF_COPY_E`
  (padrão) o upload roda no E sem alcançar a render; a parte da render (texturas, shaders) vai emprestada só onde o
  filtro acusa.
- **O que fiz, e por que diferente:** a junção fica **na trás**, sem formato novo de entrada nem mudança na frente: em
  `GpuSplit::Execute`, uma escrita de macro cuja entrada seguinte, já publicada, é escrita de macro do mesmo método do
  mesmo motor (`InlineUploadRuns::NextContinues`) pergunta ao motor (`EngineInterface::HoldMacroWord`); o
  `KeplerCompute` responde pelo upload (`Upload::State::TryHoldWord`, `InlineUploadRuns::MayHold`) e a palavra é chamada
  como não final (`ProcessData(word, false)` só enche o buffer). A última da sequência grava tudo num
  `AccelerateInlineToMemory`. Vale para **qualquer página**, inclusive as escritas pela GPU (as 59,5 mil/s com alcance e
  upload no lugar, onde está o custo), porque a sequência não sai da página do seu primeiro byte: os caches classificam
  por página, e a página dá a mesma resposta a todas as palavras. Juntar na frente mexeria no `FrontNoteEntry` (as
  posições de `PlaceUpload` com `front_release_notes=all`) e no `SendOwed` do SL-5; na trás, as entradas continuam uma
  a uma (posição, `ConsumeSink`, `MacroWriteScope`, `back_entry_position`).
- **O que a trás deixa de fazer por palavra retida:** um `AccelerateInlineToMemory` inteiro: `CatchUpRender` (o
  `SyncViewEngine` com `Fill`/`WalkStages`), a trava do buffer cache e `InlineMemory` (`UploadFlow::RunInlineMemory`:
  staging, `ClearDownload`, `SubtractGpuModified`, `FindBuffer`, `Synchronize`, a cópia gravada;
  `ReadDownloads::Queue::Replaced`), a classificação das páginas quietas (`ClassifyWrite`, `AnyQueryIn` com a trava
  disputada do query cache, `WriteMemoryWouldMark`, `AnyEntryOnPages`), `query_cache.InvalidateRegion`, a trava do
  texture cache e `WriteMemory`, `pipeline_cache.InvalidateRegion`; no caminho quieto, `AllQuiet` e a nota UM-1. Fica
  por sequência um de cada, sobre a faixa toda; o `memcpy` da palavra fica.
- **Estimativa, hipótese por leitura:** o custo é quase todo por chamada (dos 9,9%, próprio 0,9 inclui a cópia). Se as
  ~30 palavras por dispatch vierem seguidas no anel e na mesma página, as chamadas caem ~95% e a trás perde **~2 a 2,5
  ms dos ~3**; com sequências de 4 palavras, ~1,5 ms; nada, se as palavras vierem intercaladas com outros métodos (a
  linha diz: palavras retidas por sequência e as não retidas por página ou fim).
- **Ordem garantida:** só se juntam entradas consecutivas da porta; qualquer outra entrada (o lançamento 0xb0/0x107 que
  lê os bytes, um `Call` como o `SendOwed`/`LandListWord`, um `MacroEnd`, outro motor, um `Wrap`) roda depois do flush
  da sequência, como rodava depois de cada palavra: a escrita na memória do jogo e no buffer acontece na trás, em
  `Upload::State::FlushPartial`, antes de `GpuSplit::Execute` passar à entrada seguinte. A palavra só é retida se a
  seguinte já está publicada (`read_position + 1 != available` em `GpuSplit::BackLoopImpl`), e a posição lida não volta
  à frente entre uma palavra retida e a que a grava (`upload_word_held` suspende o `StoreConsumed` de 4096 em 4096; o
  do fim do lote só acontece depois da última entrada publicada, que nunca fica retida). A frente, as leituras do jogo
  e as armadilhas de `native_read_back` só veem a memória depois de posições ou semáforos posteriores à sequência.
- **Mesmos bytes (sem `verify`):** o buffer do upload é o mesmo e cada byte vai ao mesmo endereço. O que muda é como os
  caches são avisados: uma vez sobre a faixa. Diferenças possíveis, declaradas: numa página escrita pela GPU, as
  palavras depois de a página deixar de ser `GpuModified` iam por `WriteMemory` (sincronizadas na próxima vinculação) e
  agora vão no lugar com as outras (o buffer fica com os mesmos bytes, mais cedo); se a faixa juntada cobre o fim de um
  buffer registrado, `FindBuffer` pode criar ou juntar um buffer que as palavras sozinhas não pediriam.
- **Contadores** (linha `Inline upload runs (inline_upload_runs=run)`, `split`, `medium`, só fora de `word`): uploads
  inline/s e bytes/s (todos os de `AccelerateInlineToMemory`), palavras retidas/s (uploads não feitos), sequências/s e
  palavras por sequência, palavras continuadas não retidas por página ou fim de upload/s; e os que devem ser 0, contados
  em qualquer nível com a política ligada, com `LOG_ERROR` `[InlineUploadRuns]` nas 16 primeiras e alarme da linha:
  sequência gravada sobre duas páginas, palavras retidas que um upload novo achou sem gravar. Alcances evitados por
  motivo: cada palavra retida é uma chamada a menos, quieta ou com alcance; o XP-3 (`inline uploads without a
  catch-up`, `caught up`) mostra as duas contagens por chamada nos dois braços. Sem sítio novo de
  `BackStats::Enabled()`: `stats_sites.py` sem linha nova.
- **Lacunas decididas (desenho da promoção):** thread: tudo na trás (`Execute`, `Upload::State`); os contadores são
  atômicos relaxados lidos pelo relatório. Dono: `Upload::State::held_words` do motor de compute. Lifetime: a palavra
  retida vive de uma entrada à seguinte, já publicada e rodada em seguida. Fora do escopo: o `inline_data` do 3D
  (`HoldMacroWord` responde `NotPort`), o caminho de uma thread só (o `emit` de `ProcessNativeMethod` segue palavra a
  palavra) e o corte (a) do pedido, o alcance sem o `SyncViewEngine` (1,2% da trás por chamada), que fica como próximo
  se as sequências forem curtas.
- **O que derrubaria a regra:** uma entrada entre duas palavras que leia a memória ou o buffer do upload sem passar pelo
  flush (não existe hoje: toda entrada que não é a porta encerra a sequência), ou uma escrita na porta cuja página o
  cache classifique por algo além da página (o `IsRegionRegistered` por faixa, acima).

**Rodada do Windows:** uma `medio` por braço, mesma sessão: `pin combo ind sl134 qmdi idle nrte` (controle) e
`pin combo ind sl134 qmdi idle nrte iur`; duas por braço se o ganho ficar abaixo de ~2 ms. Ler: quadro, `Back thread`
(ocupada, `inline upload`), a linha `Inline upload runs` (palavras por sequência, os dois que devem ser 0), o XP-3 nos dois
braços, o brilho e a imagem; se houver captura de CPU, `AccelerateInlineToMemory` na `GPUBack`.

### 32.200 Rodada do Windows de 32.199: `iur` 34,1 ms contra `nrte` 36,3, upload inline da trás de 9,8% para 3,5% (testador, 2026-11-25; build `a437a985`, `Release`; logs `699e1a2`)

Ocarina embaixo da sacada, quatro `medio` alternadas na mesma sessão, todas pela rota (`7fa73bf5`), nenhum comando
dentro da janela. Janela de 30 s, de 5 a 35 s depois do `wait_stable` (do `quit` menos 36 ao `quit` menos 6); linhas,
média das 7 ou 8 da janela. Imagem e brilho a olho no print da cena: iguais nos quatro. As quatro fecharam sem travar.

| Partida (`pin combo ind sl134 qmdi idle nrte` +) | Quadro | `1% low` | `>40 ms/min` | Draws/quadro | Trás ocupada | `inline upload` da trás |
| --- | --- | --- | --- | --- | --- | --- |
| nada (1) | 36,1 ms | 22,0 | 46 | 24 | 92,2% | 9,89% |
| `iur` (1) | 34,0 ms | 24,1 | 14 | 20 | 91,1% | 3,43% |
| nada (2) | 36,4 ms | 22,7 | 50 | 27 | 92,2% | 9,77% |
| `iur` (2) | 34,2 ms | 22,4 | 26 | 25 | 90,9% | 3,59% |

- **Médias:** `nrte` 36,3 ms (ruído entre as duas, 0,3 ms), `iur` 34,1 ms (0,2 ms): 2,2 ms a menos, acima do ruído
  das duas partidas de cada braço.
- **`Inline upload runs` (`iur`):** uploads inline 13,2 e 13,0 mil/s (2,3 MB/s); palavras de macro seguradas 287 e 284
  mil/s; sequências 7.240 e 7.190/s, de 40,6 e 40,5 palavras; não seguradas no fim de página ou de upload 176/s.
  `runs over two pages` 0 e `held words dropped` 0 (na janela e no total), nas duas. Nenhum `[InlineUploadRuns]` com
  `LOG_ERROR`: a única linha com a etiqueta é o anúncio do modo, em `Info`.
- **`Threads:`** trás 79,9 e 79,4% (+9,2 e 9,4 de giro) no `nrte`, 78,6 e 77,6% (+9,3 e 9,9) no `iur`; frente 42,3 e
  42,2% contra 45,9 e 45,5%; jogo 86,6 e 87,7% contra 88,6 e 88,2%.
- **Leitura de volta:** `outside the address space` 0/s nas quatro; leituras que esperaram 97 e 71/s, de 3,3 e 3,2 ms, no
  `nrte`; 82 e 87/s, de 1,6 e 1,9 ms, no `iur`.
- **Ressalvas:** draws por quadro diferem (24, 20, 27, 25). Captura de CPU não feita nesta rodada (o handoff pedia
  "se der"); o quadro e o `inline upload` da trás já separam os braços.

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

### 32.202 Relato: `native_acquire_fences=idle` só onde as armadilhas de leitura armam (codador, 2026-11-25; `107b6eed..d6e1e3a5`)

Regra da promoção de 32.201 (classe contrato). Política e linha: `env-switches.md`.

```text
Item: idle só com armadilhas (32.201). Commits: `107b6eed..d6e1e3a5` (2 commits) e o deste relato.
Harnesses: policy-harness: 133 casos / 2.665 asserções, -O2 e ASan+UBSan, três ordens, mais os isolados; back-stats-harness:
  48 casos / 1.279 asserções; command-list-harness: 31 e 16 casos, `[fences-idle]` 3 casos / 37 asserções (idle e `trap`),
  `[fences-idle-fence]` 1 caso / 12 asserções (idle e `fence`), -O2, TSan, ASan, três ordens.
Mutações: 14 de 14 derrubadas por asserção (6 `naf-*` do header, 6 do puller no command-list-harness, 2 `naq-*` da linha).
msvc-check: base `02625623`, 7 arquivos: 7 conferidos, 0 achados.
Não compilou na nuvem: `puller.cpp` fora das funções que o command-list-harness extrai (o local da aquisição só pelo msvc-check).
Só o Windows confirma: imagem e quadro do Ocarina com `base-nova` (idle efetivo) e com `base-nova` + `native_read_back=fence`.
Custo esperado: por aquisição não atendida e por checagem da suspensa, duas leituras de política congelada e uma de
  `MemoryManager::UsesNativeTiling`; com `idle`, mais uma leitura atômica do aviso. Nenhum caminho por draw.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Onde se decide:** `NativeAcquireFences::EffectiveMode` (puro, `Fallback` diz o motivo); o puller o chama em
  `EffectiveFencesMode`, na aquisição (`ProcessSemaphoreTriggerMethod`) e na checagem da suspensa (`LookAtNativeAcquire`).
- **Canal nativo:** `dma_pusher.memory_manager.UsesNativeTiling()`, o mesmo fato que `BufferCache::AsyncBufferDownloads`
  nega (o cache olha o gerenciador do canal ligado). Modo de leitura: `NativeReadBackTraps`, lido uma vez (`ReadBackTraps`).
- **Log:** `[AcquireFences]`, uma vez por desfecho (efetivo, `quiet` por `fence`, `quiet` por canal não nativo). A nota
  de `idle` na linha da política passou a dizer a regra. Contador: "unmet acquires with idle in effect as quiet" na
  linha `Split drains by caller` (`medium`), contado só na aquisição.
- **Precedência:** com `fence` e canal não nativo, o motivo dito é `fence` (vale para o processo).
