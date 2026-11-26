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
| SP | pipeline sem parada global e Trás mais leve | **Base nova `encerrado`: padrão no `dev` e no `main` (32.221).** Próximo: o estudo 3 (`critical-path-study.md` 9), quando o usuário pedir | 32.215 a 32.221; `critical-path-study.md` 9 |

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

### 32.215 Relato: a base nova vira o padrão no `dev` (codador, 2026-11-25; `2f58f265..233d9af0`)

```text
Item: base nova como padrão (32.201, 32.213). Commits: `2f58f265..233d9af0` (1 commit) e o deste relato.
Harnesses: policy-harness: 133 casos / 2.717 asserções, -O2 e ASan+UBSan, três ordens, mais os isolados;
  command-list-harness: 31 + 16 casos, e os ocultos 3 + 1 com as políticas nomeadas, -O2, TSan, ASan+UBSan, três ordens;
  back-stats-harness: 48 casos / 1.289 asserções, -O2 e ASan+UBSan, três ordens.
Mutações: 45 de 45 derrubadas por asserção (policy-harness/mutants.py: os das onze entradas, o `rln-default-fenced` e a
  projeção que elas movem; controle 0 de 135); 5 de 5 (back-stats-harness/mutants.py, as linhas de política; controle 0 de 48).
msvc-check: base `2f58f265`: 11 arquivos verificados, 0 achados.
Não compilou na nuvem: `gl_rasterizer.cpp` (a linha nova) e `kepler_compute.cpp` (texto de log); só o msvc-check.
Só o Windows confirma: `play` igual a `base-nova` em quadro e imagem; `antigo` igual ao controle antigo.
Custo esperado: nenhum caminho novo; o padrão passa a ser o braço medido em 32.194 a 32.203.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Padrões** (só o índice padrão de cada entrada; nenhum modo mudou): `gpu_thread_placement` off → `pin`; `render_thread`
  off → `on`; `macro_query_reads` exact → `stale`; `gpu_written_lists` cut → `indirect`; `front_wake` sleep → `event`;
  `acquire_equal` drain → `latched`; `front_release_notes` inline → `all`; `qmd_read` flush → `inline`;
  `native_acquire_fences` quiet → `idle`; `native_read_back` fence → `trap-early`; `inline_upload_runs` word → `run`. As
  notas dos modos dizem "default since draw-path-plan.md 32.215" (as dos padrões antigos, "the default until").
- **O que roda com `play`:** `[Policy] effective` com as onze em `origin: default`; o painel de políticas vazio
  ("policies: default"); `health policies not at their default origin: none` (o perf-report lê a origem, nada a mudar).
  Linhas que passam a sair: `[RenderThread] render_thread=on ... draw_sides=split and buffer_commands=staged`,
  `[BufferCommands] buffer_commands=staged`, `[RenderThread] macro_query_reads=stale`, `[QmdRead] qmd_read=inline`, o
  `[AcquireFences]` de cada desfecho de `idle`; com estatísticas `medio`, `QMD reads`, `Read back` (três) e `Inline
  upload runs`.
- **Coerência de quem desliga uma:** `render_thread=off` deixa `stale` selecionada e inativa (o rasterizador avisa) e
  devolve `draw_sides=legacy` e `buffer_commands=direct` ao que se escolher; com `on`, `legacy` roda como `split` e `direct`
  como `staged` (dito na linha do `on`). `native_read_back=fence` deixa `idle` valendo como `quiet` (32.202, dito pelo
  puller). `gpu_written_lists=cut` ou `off` tiram só o SL-5; `acquire_equal=drain` desliga o memo de resposta (o
  `release_landing` segue `at-once`). `capture_compat=on` segue forçando `render_thread=off` e `pin` desligado.
- **Fora do Windows e do Vulkan:** `pin` avisa uma vez e não fixa nada (`gpu_thread_placement.cpp`); `render_thread` no
  OpenGL avisa e roda como `off`; nova linha `[GpuWrittenLists]` no OpenGL: sem slots, toda entrada cai no `cut`.
  `native_read_back` no OpenGL não foi conferido (hipótese: as armadilhas armam e a leitura cai no `FlushRegion`
  comum); nenhum jogo de referência roda nele.
- **Lacunas decididas:** o `Suspend` do `command-list-harness` passou a limpar o `ResumeMemo`, como `BeginSuspension`
  (com `latched` padrão, um caso de `idle` falhava em três asserções sem isso); o caso `[fences-idle-fence]` nomeia
  `native_read_back=fence`. A tabela de níveis do `back-stats-harness` ganhou as cinco linhas que agora saem por padrão,
  e o caso de políticas um segundo filho com os padrões antigos.
- **Mutantes que não aplicavam já na base `c9737fa0`:** `acquire-fences-idle-classified-compat` e os três
  `rth-projection-*` (consertados aqui); seguem quebrados, fora deste item, `gcr-inline-classified-compat`,
  `dsi-parallel-*` (três), `rdl-land-ignores-clean` e `nrb-async-named-fence`: a bateria inteira do script não roda.
- **Perfis:** `base-nova` fica como nome explícito (roda igual a `play`); `antigo` põe as onze nos padrões antigos e
  conflita com as peças que tocam uma delas (o `vibeden.ps1` para e diz a chave).
- **Rodada final do testador:** Ocarina, FE, Bananza e Pokopia, `play` contra `base-nova` (mesmo quadro, mesma imagem,
  as duas linhas `[Policy] effective` iguais salvo a origem) e `antigo` contra o controle antigo (o `play` de antes de
  `233d9af0`); conferir no log as linhas acima e o painel vazio no `play`.

### 32.216 Parecer do diff da promoção da base nova (`5d901d0d`): aprovado com [D] (revisor, subagente, 2026-11-25; registrado pelo planejador)

Leitura de código das armadilhas e da leitura de volta, da regra do `idle`, do `inline_upload_runs` e da virada do padrão
(`233d9af0`). **Nenhum [B].** SL-1, 3, 4, 5 e `qmd_read=inline` não revistos a fundo (cobertos por rodadas e `verify` 0).

| [D] | O quê | Encaminhamento |
| --- | --- | --- |
| D1 | O resíduo declarado é real: escrita da CPU segurada sobre bytes GPU-modificados pode ser sobrescrita por um pouso fora da operação de sincronia e voltar à GPU com o valor velho (`buffer_cache.h` `OnCPUWrite`, `TickFrame`, `CachedWriteMemory`); mesma classe do `PopAsyncBuffers` do padrão antigo, sem contador | contador no pouso (codador, agora); vira [B] com caso em jogo |
| D2 | 5 fechamentos limpos de 30 (32.214) | pendência do Windows antes do `main` |
| D3 | Área de leitura contra a arma ordenada só pelo TSO do x86; em ARM a leitura é comum | hipótese, sem caso; anotado |
| D4 | Com proteção seletiva (`use_reactive_flushing` desligado), `Read<T>` de página em cache não armada não pergunta mais ao rasterizador, também em canal de Switch 1 | declarado; nenhum jogo de referência roda assim |
| D5 | Sessão mista (canais nativo e de Switch 1): `idle` pode valer sem armadilha que entregue | hipótese; o log já avisa `mixed_abis` |
| D6 | No OpenGL as armadilhas armam mas a leitura não as consome, e `idle` passa a valer sem a espera | `native_read_back` efetivo `fence` fora do Vulkan, com aviso (codador, agora) |
| D7 | Mutantes `rdl-land-ignores-clean` (regex casa duas vezes) e `nrb-async-named-fence` não aplicam | consertar e rodar (codador, agora) |
| D8 | **Preexistente, do upstream:** `HandleRasterizerDownload` indexa arrays por núcleo sem limitar o índice; thread de serviço (≥ 4) escreve fora do array | limitar como na escrita (codador, agora) |

### 32.217 Complemento ao parecer da promoção da base nova (`5d901d0d`) (revisor, 2026-11-25)

**Veredito:** aprovado com [D]. [B] abertos: nenhum. As observações de 32.216 continuam aplicáveis.

- **[D] D9 — O pin do Windows reserva o núcleo de R mesmo quando o OpenGL desliga R.** `SessionPlan`
  toma a decisão pelo `render_thread` selecionado (`gpu_thread_placement.cpp:61–75`). O OpenGL
  avisa e executa sem a thread (`gl_rasterizer.cpp:134–138`). Então `MakePlan` pode excluir o núcleo
  da máscara aplicada ao convidado (`gpu_thread_placement.h:58–93`, `cpu_manager.cpp:183–190`).
  Com seis núcleos iguais de um processador lógico cada, a sonda deu máscara do convidado `0x31`
  com a reserva de R e `0x39` sem ela. Com quatro, a reserva faz o pin inteiro cair no aviso de
  topologia, embora o plano com dois núcleos reservados caiba. A promoção expõe esse caso em
  `play`; ainda não há queda de quadro medida no OpenGL. O plano de afinidade deve consultar o modo
  efetivo antes de reservar R e dizer no log quais papéis ficaram sem afinidade.

**Rodou:** sonda C++ com as strings extraídas do arquivo de perfis. As 46 políticas selecionam os
mesmos modos em `play` e `base-nova`, nenhuma aparece no painel por `NonDefault`, e as 46 em
`antigo` batem com o registro anterior. A sonda também conferiu os dois exemplos de afinidade.
Leitura do caminho de `NonDefault` ao overlay, da origem de política no `perf_report` e dos avisos
de pin fora do Windows e de render no OpenGL. **Não rodou:** partidas, overlay ao vivo ou
fallbacks em máquina real. A rodada final ainda mede equivalência em quadro e imagem.

### 32.218 Relato: `draw_handoff` retirado, D1, D6, D7 e D8 de 32.216 (codador, 2026-11-25; `f15e85cf..d78f5f8b`)

```text
Item: fecho da base nova (32.214, 32.216). Commits: `f15e85cf..d78f5f8b` (8 commits) e o deste relato.
Harnesses: policy-harness: 134 casos / 2.761 asserções, -O2 e ASan+UBSan, mais os isolados; frame-stats-harness: 538 casos
  / 1.354.835 asserções, -O2, TSan, ASan; back-stats-harness: 48 casos / 1.289 asserções, -O2 e ASan+UBSan, três ordens;
  list-diag-harness: 136 casos (3 [!shouldfail]), -O2, TSan, ASan+UBSan, dois grãos, três ordens; command-list-harness:
  31 + 16 casos e os ocultos 3 + 1, -O2, TSan, ASan+UBSan, três ordens.
Mutações: 8 de 8 derrubadas por asserção no policy-harness (iur-default-word, iur-note-missing, a projeção nova do iur,
  nrb-projection, os dois de D7, nrb-backend-ignored e -inverted; controles 11 de 11); 2 de 2 no command-list-harness
  (acquire-effective-*); 4 de 4 manuais do ForEachHeld (sem a fila, sem a transformação corrente, grão trocado, offset
  perdido), desfeitas.
msvc-check: base `b4ae8255`: 19 arquivos verificados, 0 achados.
Não compilou na nuvem: `vk_rasterizer.cpp`, `vk_graphics_pipeline.*`, `maxwell_3d.*`, `memory.cpp`, `gpu.cpp`,
  `video_core.cpp`, `buffer_cache*.h` (o pouso); só o msvc-check.
Só o Windows confirma: o `walk` igual ao de antes; o contador de D1 no Ocarina; a linha [ReadBack] de D6 no OpenGL.
Custo esperado: nenhum caminho por draw novo (o walk volta ao corpo de antes de 32.193); D1 só com `medio`: por pouso,
  o mutex do registro e quatro guardas do gerenciador sujo sem disputa; D6: uma leitura da configuração por acquire.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **`draw_handoff`:** o `walk` voltou byte a byte ao de `e5e1edb5~1` (`FillStages`, `CaptureHandles`, `ProcessCBBind`,
  `HandleCapture` sem `SameAs`); o registro tem 45 entradas, `inline_upload_runs` é a 45ª; um `EDEN_POLICY` que nomeia
  `draw_handoff` agora é política desconhecida (erro, nada aplicado), com caso próprio.
- **D8, desvio do pedido:** em vez de `sys_core` com `sys_core_guard`, a thread de serviço não guarda área e usa um
  scratch próprio por thread. Motivo: a guarda ficaria presa durante `OnCPURead`, que pode esperar a leitura de volta, e
  o núcleo 3 escrevendo atrás dela (por exemplo o semáforo que libera a GPU) fecharia um ciclo. Custo: a thread de serviço
  pergunta ao rasterizador a cada leitura de página em cache.
- **D6:** `VideoCore::EffectiveNativeReadBack` (pura em `NativeReadBackOnBackend`) vale para o GPU e para a regra do `idle`
  na frente (agora por chamada, não estática: o backend é da sessão); o cache de buffers do OpenGL não arma
  (`IS_OPENGL`). `memory.cpp` segue no modo selecionado (só autoriza armar). As linhas `Read back` das estatísticas
  seguem saindo pelo modo selecionado no OpenGL (com zeros); o `back-stats-harness` não liga `video_core.cpp`.
- **D1:** conta em todo pouso de `LandReadDownload` (leitor, `TickFrame` e operação de sincronia), não só fora da
  operação: o risco é o mesmo. É um piso: o que um `Gather` já tirou e `OnCachedWrites` ainda não aplicou não aparece.
  O log (4 primeiras, depois potências de dois) só sai com `medio`.
- **D7:** além do conserto, `nrb-backend-ignored` (novo) não compilava sob `-Werror` e ganhou commit próprio; o
  `command-list-harness` deixou de compilar entre `b6014a4f` e `d78f5f8b` (falta da função na fixture).

### 32.219 A base nova como padrão em títulos de Switch 1 e no Ocarina, a olho (usuário, 2026-11-25; registrado pelo planejador; sem logs no repositório)

- **Switch 1:** Fire Emblem Engage e Kirby, testados antes, abrem e rodam com a base nova como padrão. Teste de fumaça, sem
  A/B nem medida; o que a promoção pedia (32.201) era o jogo de Switch 1 não quebrar, porque as armadilhas não armam
  fora dos canais nativos e o `idle` cai para `quiet` (32.202).
- **Ocarina:** chega a ~30 FPS com o brilho certo; o teto `idle` sem armadilhas (brilho errado) ficava em ~32 ms.
- **D2 encerrado** (usuário): a contagem de fechamentos parou porque o testador se perdia no fechamento; um travamento
  novo vem com dump. **D9 fica como legado** (usuário): ninguém usa OpenGL; não se corrige.
- **Pendência antes do `main`:** só a rodada final do testador.

### 32.220 Rodada final da base nova: `play` e `base-nova` iguais, e a rodada encurtada (usuário, 2026-11-25; `1e442b62`; duas capturas do overlay)

- `play` 31,4 ms (32 FPS, `1% low` 27,4, `>40 ms/min` 0) e `base-nova` 31,1 ms, os dois com `policies: default`: o
  perfil só repete os padrões, então comparar os dois é comparar a mesma coisa (usuário). O par `antigo` contra `play`
  também sai: o ganho já está medido em vários pares (32.194, 32.197, 32.200).
- **Falta só ler o contador do D1** numa partida `medio` do Ocarina. Com ele em 0, a base nova está terminada.

### 32.221 A base nova aprovada pelo usuário e levada ao `main` (usuário, 2026-11-26)

- **Aprovada** a pedido do usuário, com a revisão aprovada com [D] (32.216, 32.217) e o fecho (32.218). O contador do D1
  não foi lido numa `medio` antes do `main`: fica como conferência na próxima partida com estatísticas; diferente de 0
  vira defeito.
- **`main` avançado até o `dev`** sem merge (`AGENTS.md` 3): marco "base nova", Ocarina embaixo da sacada de 41,5 para
  ~31 ms com o brilho certo; FE −5, Bananza −3, Pokopia igual.
- **Próximo:** o novo planejamento (estudo 3, `critical-path-study.md` 9), quando o usuário pedir.

