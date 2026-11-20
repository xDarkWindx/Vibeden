# Caminho do draw: plano

Plano do trabalho grande de desempenho na thread de trás: o draw guardado, as escritas de registrador em bloco e os
custos fixos por draw. A ordem entre este e os outros itens está em `plan.md`; a medida que o motiva, em
`speed-round.md` V10.1 a V10.6. Estado: **rascunho para o usuário e para o revisor**; nada daqui foi ao codador além
da medida (DP0). Revisão arquitetural de 2026-11-14: separação de responsabilidades, Regra da Dependência e camadas
concêntricas (3.1 a 3.3). São requisitos propostos para o desenho fechado; não há ganho nem integração demonstrados.
As versões anteriores das seções 2 a 7, 9 e 10, e as seções 11 (E2a, desenho) e 12 (DT), estão em `history/draw-path-plan-record.md`.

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
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional (26.2); PD-2 E1–E3 `aprovado`; E4 `aprovado` (B8 fechado, 29.21); **E4e (`handle_tables`) `bloqueado` (PD2-E4e-B1, 31.2); E5 (contagem, clear, relatório, reset e draw sob folga de amostras) `aprovado` (B1 32.5; B3/B4' 32.9; Windows pendente)** | 24, 29, 31, 32 |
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

## 29. PD-2 pela fronteira do Fritchii v6: uma thread de render alimentada por draw (planejador, 2026-11-18; desenho por etapas; classe contrato)

**Evidência.** Mesma máquina, sacada: Fritchii `v6.0` 50 FPS com três threads de GPU sobrepostas (frente 18,8 ms, trás
19,3, render 19,3 por quadro); nós 22 a 24 com duas que se revezam (`performance-roadmap.md` 1). Levantamento por
subagente no `xFritchx` `fritchii-v6` (`c36d853`), lido e não rodado; relato em `.git/fritchii-v6-survey.md`, não
versionado. As estimativas de ganho abaixo saem do perfil do v5.8.4 (26.3) e são **hipótese**.

**O que o v6 fez (`one_follower.*`, `vk_one_follower_draw.*`, `vk_mem_stage.*`).** Um estágio novo, `GPURender`, entre a
trás e o worker do Vulkan (que não mudou). **Um pacote por draw** num anel de um produtor e um consumidor; **a trás
corre à frente sem junta por draw**. A trás fica com `FlushCaching`, a busca do pipeline, o lado dos buffers (binds,
uploads e cópias gravados **por valor** num segundo anel) e as palavras de handle de textura. A de render roda o lado
das texturas, o `Configure` (descritores), alvos de render, estado dinâmico, queries e todo `scheduler.Record`, sobre
uma cópia própria dos registradores, conferida contra a engine real. Quando a trás precisa de algo que é da de
render (leitura de volta, invalidação de textura, fence), ela "empresta": estaciona, a de render alcança e roda o
código da trás. Geral, sem teste de título. **Por que PD-1b deu ~1 ms (26.2):** juntava a cada draw.

**Etapas, cada uma desligável e com portão.**

| Etapa | O que entra | Portão |
| --- | --- | --- |
| E1 | lado dos buffers **por valor**, ainda na mesma thread: os `scheduler.Record` do `vk_buffer_cache.cpp` viram comandos num pacote, reproduzidos em ordem logo depois | neutro: imagem igual e quadro dentro de ±1 ms; conferência do pacote contra o caminho direto |
| E2 | a thread de render, com **todo** draw emprestado | mede o preço do salto; nenhum ganho esperado |
| E3 | cópia de registradores da de render, deltas por pacote, conferências que têm de dar 0 | 0 diferenças nos quatro jogos |
| E4 | draws indexados e de arrays deixam de ser emprestados; a trás corre à frente | ganho: 8 a 11 ms da trás (hipótese); se < 3 ms, parar e ler os contadores de empréstimo |
| E5 | clear, query, fence, `wait_for_idle` e dispatch como operações postadas | 2 a 5 ms (hipótese) |

**Contratos.** Produtor único do scheduler (a de render, a partir de E2); dono dos caches: buffers na trás, texturas,
pipelines e queries na de render; W1 por gerenciador, com as invalidações de textura emprestadas até existir carimbo
de página; vida dos buffers presa ao tick do pacote que os usou, não só aos 8 quadros; a frente continua sem
consultar cache. `draw_sides=split` (24.3) já separa os dois lados e é a base; `parallel` (26) sai quando E4 entrar.

**Não se porta:** o remendo "sombras em degraus" (código do jogo, por título). **À parte, exatos e pequenos, depois de
E1:** download da corrida inteira escrita pela GPU numa leitura do jogo (`EXP112`), leitura do relógio sem sair do
código compilado, leituras de volta em fila própria, build por perfil no MSVC.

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

### 32.27 Causa do `Lote1-B1` e premissa do `C3-E2` derrubada (revisor, 2026-11-20; logs `20261120-083545_Main_custom_ff92267`, `acquire_answer=verify`)

- **Isolamento (medido):** `acquire_answer=drain` roda; `base; EDEN_POLICY=acquire_answer=verify` roda o jogo inteiro
  (21,96 FPS, `verify: late 1332, unlanded 0, wrong 0, decreased 0`). O release ligado do back (C3-E2) está inocente;
  nenhuma decisão resume cedo.
- **Causa (verificada no log e no código):** os `late` são todos acquires de **igualdade** em `0x2913ed1000`, um
  contador escrito por report 3D (`producer 3`) que sobe 1, 2, 3… 0x2b; o valor publicado já era o pedido e a palavra
  drenada também. Pelo `C3-E1-B1`, o publicado não responde `EQUAL` → `NotMet` → no poll, `OnPoll` devolve `Wait` até a
  válvula de 1 ms (`acquire_answer.h` `OnPoll`; 885 esperas/s). Se o contador passa de N para N+1 durante a espera, o
  `== N` nunca mais é verdade e o canal fica suspenso para sempre: é o travamento de `20261120-083003` (canais 2 e 3
  pedindo 2 com o contador já adiante). A premissa de 32.20 item 1 ("esperar só atrasa") vale para `GEQUAL`, não para
  `EQUAL`. O `verify` não trava porque drena e lê a cada poll.
- **Fecha quando:** um poll de `AcquireEqual` nunca devolve `Wait` (drena e lê na hora, como antes do Lote 1), com teste
  "contador passa do alvo durante a espera" e mutante que reintroduz o `Wait`. Com isso o `C3-E1` para `EQUAL` só
  aproveita a nota `Known` na fila; o corte dos polls de igualdade some. Retirada: "o `C3-E1` corta os ~985 polls/s"
  (32.20 item 1).
- **Premissa do `C3-E2` derrubada (medido, mesmo log):** `met by a queued release 0/s`; acquires drenados por produtor
  publicado: QMD 3/s, `none` 43/s; os ~1.650/s `fresh not met` são acquires de igualdade sobre palavras escritas por
  **report 3D**, não por QMD. As notas de QMD inline não atacam o drain deste jogo. O alvo real é anotar no front o
  release do report de semáforo do 3D (payload conhecido no registro), como já se faz com o do puller; desenho novo,
  com a mesma regra de igualdade acima.
- **Desempenho na janela (verify, que drena como `drain`):** front esperando o back 48,8%, igual ao `382d561`. O Lote 1,
  como entregue, não mexe no teto.

### 32.28 Desenho fechado — `Lote1-B1` (`AcquireEqual` sem `Wait`) + `C3-E3` (anotar report 3D no front) (planejador, 2026-11-20; sobre `0cca793f`; classe: contrato)

**Contexto medido (`20261120-083545_Main_custom_ff92267`, `acquire_answer=verify`):**
- O `D1` fechou o mistério do tempo de `E` fora da CPU: `back idle 20.606/s (10,9 us), slept 1% (169,4 ms/s asleep)` —
  ~7,7 ms/quadro eram `BackLoopImpl` dormindo à espera do front preso em `3.571 drains/s` (`49,1%` do segundo).
- Nos acquires (`fresh 2.655/s`, `polls 1.105/s`): `QMD 513/s + QMD add 445/s` já passam por `PublishedWords`; o muro
  são os **`1.650/s` `fresh not met`** (`AcquireEqual` sobre palavras escritas por **report 3D**) e os **`885/s` polls
  de igualdade** que travavam no `Wait` de 1 ms (`32.27`). `C3-E2` (QMD inline) permanece por ser inofensivo e verificado
  (`unlanded 0, wrong 0`), mas sem expectativa de ganho neste jogo.

Dois commits independentes, nesta ordem:

1. **`Lote1-B1` — poll de `AcquireEqual` nunca devolve `Wait` (`acquire_answer.h`, `puller.cpp`):**
   - **Regra:** `OnPoll(std::uint32_t op, const Decision& decision, bool idle, bool valve_open)` recebe `op`.
     - `MetByQueued` / `MetByPublished` → `{PollStep::Resume, DrainCause::None}`.
     - Se `op == OpAcquireEqual`: qualquer outra resposta (`NotMet` ou `Drain`) devolve `{PollStep::Drain, DrainCause::Reason}`
       (nunca `PollStep::Wait`, nem com `!idle && !valve_open`). Um contador que passa de `N` para `N+1` durante uma espera
       não pode mais ser perdido.
     - Para `OpAcquireGequal`, o comportamento não muda (`Idle`, `Valve`, `Wait`).
   - **Chamador (`puller.cpp`):** passa `native_acquire->operation` para `AA::OnPoll`; `poll_equal_waits` / `valve` /
     `idle` passam a registrar `0/s` no log (confirmando o contrato em execução).
   - **Testes + mutante (`frame-stats-harness`):** caso explícito "contador passa do alvo durante a espera" (`AcquireEqual`
     em `NotMet` de `Known` curto, `NotMet` de `published`, e `Drain(NoQueuedRelease)` com `idle=false, valve_open=false`
     → sempre `PollStep::Drain`), mais mutante que reintroduz `PollStep::Wait` para `AcquireEqual`.

2. **`C3-E3` — anotar `ReportSemaphore` do 3D no front (`maxwell_3d.h`, `maxwell_3d.cpp`, `acquire_answer.h`, `gpu_split.h`):**
   - **Caminho no código (verificado):** `ProcessQueryGet` (`maxwell_3d.cpp:749-788`) só roda em
     `MAXWELL3D_REG_INDEX(report_semaphore.query)` (`ShouldExecute` true; não há `reduction_enable` no 3D). Os quatro
     registradores `report_semaphore` (`0x1B00..0x1B03`) ficam em `fs.regs` no front e não são `MacroBackWritable`
     (acrescentar `static_assert(!MacroBackWritable::Of(..., false))` para `payload` e `query`, além de `address_high/low`).
     Sob `ReleasesLandAtOnce`, tanto `short_query != 0` (4 B, `IsAFence` → `SignalFenceCoalesced`) quanto `short_query == 0`
     (16 B, `HasTimeout` → `PublishEarly`) aterrissam na hora para `QueryType::Payload` (`query_cache.h:356-380`).
   - **Decodificação pura:** cabeçalho puro (ou helper em `acquire_answer.h`) recebe `report_semaphore.query` bruto e
     devolve a ação de nota: `KnownRelease(bytes)` (`Operation::Release` && `Report::Payload`, `bytes = short_query ? 4 : 16`),
     `UnknownWrite(bytes)` (`Operation::Release` com `report != Payload`, ou `Operation::ReportOnly`), ou `None`
     (`Acquire` / `Trap`).
   - **Front (`Maxwell3D::FrontWrite` e `FrontCallMultiMethod`):**
     - Em `FrontCallMultiMethod`, quando `method == MAXWELL3D_REG_INDEX(report_semaphore.query)` e `split.ReleaseNotes() != nullptr`,
       despachar palavra por palavra via `FrontWrite(..., false)` para manter um único caminho (1:1 com `ProcessQueryGet`).
     - Em `FrontWrite` (`method == report_semaphore.query`, `sent == Outcome::ExecutableSent`), se
       `split.ReleaseNotes() != nullptr && split.Active()`:
       - Lê `translation = {memory_manager.GetID(), memory_manager.CommandMapGeneration()}` antes de traduzir `address`
         (`C3-B2`, protocolo `map_generation.h`).
       - Se `KnownRelease(bytes)` e `address` traduz para `device`: enfileira
         `split.Defer([this, target] { pending_query_target = target; })` **antes** do `split.Method`/`split.MacroWrite`;
         **depois** do envio (posição após a entrada), chama `split.NoteRelease(device, payload, bytes, translation)`
         (mesma regra do puller: 4 B → word 0 `Known`; 16 B → word 0 `payload` `Known`, word 1 `0` `Known`, words 2–3 `Unknown`).
       - Se `UnknownWrite(bytes)` e `address` traduz para `device`: **depois** do envio, anota `Unknown` nas `bytes/4`
         palavras (`NoteUnknown` / `Note(..., false)`), invalidando eventual nota `Known` antiga no endereço; sem `Defer`.
   - **Back (`Maxwell3D::ProcessQueryGet` e `LeaveFront`):**
     - `const auto target = std::exchange(pending_query_target, {});` no início de `ProcessQueryGet` (e reset em `LeaveFront`).
     - No `case Operation::Release:`: publica via `AA::Publish(target, QueryAtDevice, Query)` (com `LogBudget` em erro de
       `QueryAtDevice`, igual a `Puller::PublishRelease`).
   - **Limite declarado (honesto):** se o report 3D já foi consumido pelo back quando o `AcquireEqual` chega
     (`cell.position <= consumed`), `C3-E1-B1` continua impedindo resposta por `PublishedWords` e o acquire drena com
     segurança. Em `noted` (sem o drain artificial do `verify`), o front abre folga à frente do back e os `AcquireEqual`
     encontram a nota `Known` na fila (`MetByQueued`).
   - **Testes + mutantes (`frame-stats-harness`):** decodificação dos 4 casos de `ReportSemaphore::query` (short/long,
     Payload vs outro report, ReportOnly, Acquire/Trap), `NoteUnknown` de 4 B e 16 B invalidando nota `Known` anterior,
     e `AcquireEqual` acertando `MetByQueued` após `NoteRelease` de 4 B e 16 B; mutantes correspondentes.

**Critério de pronto (Windows, 1 rebuild):**
1. `play` (`acquire_answer=noted`, padrão) entra no jogo, passa da sacada e roda sem travar (`Lote1-B1` fechado).
2. `base; EDEN_POLICY=acquire_answer=verify` sai com `unlanded 0`, `wrong 0`, `decreased 0` e `poll_equal_waits 0/s`.
3. `base` com stats (`noted`) mostra `met by a queued release > 0/s` e queda medida dos `3.571 drains/s` e de
   `front waiting on the back` (`49,1%`).
4. Só após (1)–(3) limpos, medir `base` sem stats e `combo` (`render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale`)
   com e sem stats (inclusive `occl-lean candidates/s` e `park sleep` do `D1`).

### 32.29 Parecer do desenho `32.28` (`Lote1-B1`, `C3-E3`) sobre `3a2919ee` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Os dois commits podem ir ao codador.

- **[D] C3-E3-D1 (premissa medida só em parte):** que os ~1.650/s `fresh not met` sejam acquires de igualdade sobre
  palavras de report 3D vem das linhas do `verify` (as 16 primeiras e as potências de 2, todas em `0x2913ed1000`,
  `producer 3`). O contador `drained_producer` do D1 só conta `Answer::Drain`, não `NotMet`. Alternativa barata no mesmo
  commit: contar `NotMet` (fresco e poll) pelo produtor da nota ou publicação, para a rodada provar o alvo.
- **[D] C3-E3-D2 (de onde vem o ganho):** a nota só responde se o back ainda não consumiu o report quando o acquire
  chega (`cell.position > consumed`); se consumiu, o publicado não responde `EQUAL` (C3-E1-B1) e o acquire drena. Com
  ~3,5k drains/s, o back fica em dia logo depois de cada drain. Contar, por `NotMet` de igualdade, os casos em que a
  palavra tinha nota `Known` já consumida com valor igual ao pedido: se forem a maioria, o ganho pede outra peça, por
  exemplo invalidar `PublishedWords` quando a CPU do jogo escreve na página do semáforo (tornaria o publicado
  confiável para `EQUAL`).
- **[D] Lote1-B1-D1:** com `EQUAL` sempre drenando no poll, os ~885 polls/s voltam a drenar como antes do Lote 1; o
  critério "queda dos 3.571 drains/s" depende só do C3-E3.
- **Fora do diff:** nada.

Conferido no código:
- **Front vê o report:** `report_semaphore` (endereço, payload, query) não é escrevível por macro no back
  (`macro_back_writable.h:23-24` e `Of`, faixa `report`), então a escrita da `query` passa pelo front, que já anota
  esses reports para o MD (comentário do mesmo arquivo).
- **O report aterrissa na hora:** `ProcessQueryGet` (`maxwell_3d.cpp`) põe `IsAFence` no curto e `HasTimeout` no
  longo; o curto `Payload` cai em `SignalFenceCoalesced` imediato sob fences não atrasadas (`fence_manager.h:84-95`), o
  longo em `PublishEarly` (`query_cache.h`), coerente com `ReleasesLandAtOnce`.
- **Lote1-B1:** `OnPoll` com `op` e sem `Wait` para `AcquireEqual` fecha o mecanismo de 32.27; o acquire fresco já
  drena e lê.

**Rodou:** só leitura. **Não rodou:** harness, mutantes, `msvc-check` (sem diff).

### 32.30 Desenho fechado — Lote 2 (`BC-U1`, `BC-G1`, `PD2-E5-I1`) rumo a 45–55+ FPS (planejador, 2026-11-20; sobre `99d3fd00`; classe: contrato)

**Contexto medido e unificado (`ConversaDefinitiva.md` Rodadas 5–12):**
- **Base (`382d5611a8-Ocarina-play.json`, `43,7 ms`):** o gargalo é CPU em `GPUBack` (`E` = **`35,28 ms/f`**; `PrepareDraw` `17,74 ms`, `Compute` `3,26 ms`, `QueryGet` `1,62 ms`, `Clear` `1,34 ms`, `SyncPoint` `1,03 ms`, despacho/métodos `~6,8 ms`, `BackLoopImpl` spin `3,54 ms`). A GPU está faminta (`Engine Active 3D 32,7%`, `GPU Idle 67,3%` no Nsight; `MsGPUBusy ~40 ms` era `TurboMode` por `force_max_clock=true`).
- **Piso (`20261120-105420`, `diag_skip=draws-dispatches`, `19,5 ms` / `51–53 FPS`):** `Front` limita em **`17,0 ms/f`**, igual ao Fritchii v6.2 (`16,4 ms`); drains caem para `7,7%` (`1,5 ms/f`) mesmo com `5.205 drains/s`. `Lote1-B1` (`46b9b80d`) já está validado sem travar (`poll_equal_waits 0/s`). A plugagem 3D de `C3-E3` fica pausada (a parte pura `af5076fb` fica intacta).
- **Combo (`382d5611a8-Ocarina-thread-pin-inline.json`, `45,1 ms`, ANTES de `M1+B5`):** `GPURender` (`R`) já trabalha apenas **`15,0 ms/f`** (abaixo dos `16,7 ms` do Fritchii v6.2!) e gira ocioso `13,9 ms/f`. O teto do Combo era `E`:
  - `Park` já cortado no `dev` mas **ainda não medido**: `M1` (`FlushRegion` `4,04 ms/f`) + `B5` (`FragmentBarrier` `0,81 ms/f`) = **`4,85 ms/f`**.
  - Trabalho real de `E` em `TryPostDraw` (`10,89 ms/f`): **buffers = `6,40 ms/f`** (`BindHostGraphicsUniformBuffer` `1,89 ms/f`, `UpdateGraphicsBuffers` `1,43 ms/f`, `BindHostGeometryBuffers` `0,88 ms/f`, `SynchronizeAndMarkStorageBinding` `0,63 ms/f`, `BindGraphicsStorageBuffer` `0,34 ms/f`, overhead `~1,2 ms/f`) + `CaptureHandles` `1,76 ms/f` + `Fill/Pack` `1,06 ms/f` + `Pipeline` `0,72 ms/f`.
  - `Park` restante em `E`: `AccelerateInlineToMemory` **`~1,4 ms/f`** (`2,26 ms` combo vs `0,87 ms` base), `LendDraw` `1,39 ms/f`, `ResetCounter` `0,59 ms/f`.
- **Comparação com o Fritchii v6.2 (`55 FPS` = `16,2 Front | 16,3 Back | 16,7 Render`):** o trabalho total de CPU é parecido (`~33 ms` lá vs `~35 ms` aqui na base); lá ele ganha dividindo ~50/50 entre `E` e `R` sem `Park`, **mais** otimizações padrão no buffer cache (`UniformStreamReuse` ligado por padrão lá!). Logo, o caminho que ataca **Base E Combo** simultaneamente é cortar o custo real de buffers em `E` (`BC-U1` + `BC-G1`, ~`4,2 ms/f` combo / ~`4,9 ms/f` base) **e** zerar o maior `Park` restante (`PD2-E5-I1`, ~`1,4 ms/f` combo).

Três commits independentes, nesta ordem (todos sem `if` por jogo; cada memo tem modo `off|on|verify` e contadores atrás de `BackStats::Enabled()`):

1. **`BC-U1` — Reuso de UBO stream (`uniform_stream_reuse=off|on|verify`, padrão `on` no `dev`, exato selecionável `off`):**
   - **Alvo medido:** `BindHostGraphicsUniformBuffer` (`buffer_cache.h:1250-1335`) = **`1,89 ms/f`** no Combo (`ReadBlockUnsafe 0,70 ms` + `StagingBufferPool::Request 0,22 ms` + `memcpy`/overhead) e **`~2,1 ms/f`** na Base. Hoje todo draw aloca e copia cada UBO pequeno (≤ 4 KiB) de novo. Referência: `xFritchx` `uniform_stream_reuse.h` (padrão ON lá).
   - **Desenho próprio melhorado (zero estado global):**
     - Cabeçalho puro `src/video_core/buffer_cache/uniform_stream_reuse.h` (**membro de `BufferCache<P>`**, nunca `static` global, serializado por `buffer_cache.mutex`, que já cobre `E` em `TryPostDraw` e `R` em `LendDraw`).
     - Tabela de cópias: `NumPrivate = 5 * 18` (1 slot privado por `(stage, slot)`) + `256 * 2` (2-way por hash de `(device_addr, size)`), armazenando `Copy{ref, tick, address, size, serial}` e buffer plano de `MaxBytes = 4096` por entrada (`NumCopies * 4096` bytes alocados em `make_unique_for_overwrite`).
     - **Tempo de vida (verificado em `vk_staging_buffer_pool.cpp:109-230`):** `runtime.StreamEpoch()` retorna `scheduler.CurrentTick()`. Tanto `TryGetStreamBuffer` (`:221`, incluindo caminho `S1` sem lock) quanto `GetStagingBuffer` (`:286,:338`) carimbam `scheduler.CurrentTick()`, e `submit_gate` + `capped_ticks` (`PD2-E4-B3`) garantem que o tick atual nunca é reciclado enquanto `CurrentTick()` não avança. Mudou o tick → hit recusado, entrada renovada.
     - **Sem TOCTOU + in-place compare:** quando `device_memory.GetPointer<u8>(device_addr)` cobre uma faixa contígua dentro de uma página de 4 KiB (`(device_addr & 0xFFF) + size <= 0x1000`), compara `memcmp` direto contra `Copy` (zero cópia em hit!). Em miss (ou faixa cruza página), copia uma única vez do guest para o slot de `Copy` e daí para `BindMappedUniformBuffer` (evita divergência entre o comparado e o enviado à GPU).
     - **Miss-streak guard (`EXP115`):** se um `(stage, slot)` acumula 8 misses seguidos, entra em bypass direto (`direct = 64` binds sem `memcmp` nem cópia extra), reavaliando após 64 binds — evita regressão em UBOs que mudam todo draw.
     - **Runtime (`vk_buffer_cache.h:181-188`):** adicionar `StreamUniformRef{VkBuffer buffer; VkDeviceAddress device_address; u32 offset;}`, `LastStreamUniformRef()`, `RebindStreamUniform(ref, size)` (chama `guest_descriptor_queue.AddBuffer(ref.buffer, ref.device_address, ref.offset, size)`) e `StreamEpoch()` (`scheduler.CurrentTick()`). No backend OpenGL / não-reusável, guarda `if constexpr` (sem custo nem mudança).
     - **Política L4 `uniform_stream_reuse=off|on|verify`** (`policy.h`, `env-switches.md`): `on` padrão no `dev`; `off` restaura caminho original; `verify` faz o lookup/reuso em paralelo com a leitura direta e compara byte a byte (qualquer divergência conta `verify_mismatches` e loga com `LogBudget`).
     - **Contadores (`BackStats::Enabled()`):** `hits`, `misses`, `direct_skips`, `bytes_saved`, `verify_mismatches`.
   - **Teto previsto:** `~1,0–1,4 ms/f` em `E` (Base e Combo) + menor pressão em `StagingBufferPool` e `VulkanWorker`.
   - **Testes + mutantes (`frame-stats-harness`):** cabeçalho puro `uniform_stream_reuse.h` — hit privado, hit por range 2-way, invalidação ao mudar `StreamEpoch()`, miss quando bytes mudam, miss-streak 8 → bypass 64 → retorno, `verify` detectando divergência, e mutantes cobrindo epoch, comparação de bytes e bypass.

2. **`BC-G1` — Memo exato de atualização e sincronização de geometria (`geometry_bind_memo=off|on|verify`, padrão `on` no `dev`, exato selecionável `off`):**
   - **Alvo medido:** `UpdateGraphicsBuffers` (`1,43 ms/f` Combo / `~1,8 ms/f` Base) + `BindHostGeometryBuffers` (`0,88 ms/f` Combo / `~1,0 ms/f` Base) = **`2,31 ms/f` Combo / `~2,8 ms/f` Base**. Referência: `xFritchx` `buffer_cache.h:7310,7371,8995` (`KeepGeometryBinding` + `SynchronizeGeometry`).
   - **Desenho próprio (100% exato, sem relaxamento):**
     - Cabeçalho puro `src/video_core/buffer_cache/geometry_binding_memo.h` (membro de `BufferCache<P>`, serializado por `buffer_cache.mutex`).
     - **Parte A — `UpdateMemo` (`UpdateIndexBuffer` + `UpdateVertexBuffer`, 33 slots: 32 vertex + 1 index):**
       - Chave: `{binding_epoch, map_generation, address_space_id, gpu_addr_begin, gpu_addr_end_or_size, enable}`.
       - `binding_epoch` em `BufferCache<P>` sobe em todo `CreateBuffer` e `DeleteBuffer` (`buffer_cache.h:2462,2930`) — único lugar onde `slot_buffers` muda de dono ou intervalo.
       - `map_generation` lido de `gpu_memory->CommandMapGeneration()` **antes** da resolução; se `!VideoCommon::MapGeneration::Stable(gen)` ou `CommandMapGeneration()` mudou após resolver, nem dá hit nem grava o memo (`C3-B3` aplicado a bindings!).
       - Em `UpdateVertexBuffer`: se `array.enable == 0`, retorna `NULL_BINDING` direto sem chamar `GpuToCpuAddress` (como no Fritchii).
       - Em hit (`on`): reutiliza o `Binding` salvo sem `GpuToCpuAddress`, `MaxContinuousRange` nem `FindBuffer`.
     - **Parte B — `SyncMemo` (`BindHostIndexBuffer` + `BindHostVertexBuffers`, 33 slots):**
       - Em `WordManager` (`word_manager.h:157-163,345`), adicionar `u64 dirty_gen = 1;` incrementado nos **exatos 3 sites** onde `cpu_hint = true` é levantado (`ChangeRegionState` habilitando `CPU` ou `CachedCPU`, e `FlushCachedWrites`).
       - Em `MemoryTrackerBase` (`memory_tracker_base.h`), adicionar `bool DirtyGenerationSum(VAddr addr, u64 size, u64& out_sum) const`: percorre os managers que cobrem `[addr, addr + size)` sem criar novos; se qualquer manager for `nullptr` (ou faixa > 64 MiB), retorna `false`; caso contrário retorna `true` com a soma dos `dirty_gen`.
       - **Guarda de exatidão:** desabilitado quando `Settings::IsGPULevelHigh()` / `Accurate` (onde downloads/GPU-modified seguem regras estritas). Quando ativo (`on`), se `DirtyGenerationSum(device_addr, size, gen_before)` retorna `true` e casa com `(device_addr, size, gen_sum)` do slot, **pula `SynchronizeBuffer`** (o range foi deixado limpo nessa soma e nenhum manager ganhou bit `CPU`/`Untracked` desde então). Em miss, chama `SynchronizeBuffer`; se `DirtyGenerationSum` depois == `gen_before`, grava o memo.
       - **Invalidação:** `Clear()` em mudança de canal (`BindChannel`) ou `DeleteBuffer` (ou via `binding_epoch` na chave do `SyncMemo`, que também garante que `buffer_id` não mudou!). Incluir `buffer_id` + `binding_epoch` na chave do `SyncMemo` elimina qualquer risco de reuso após realocação de buffer.
     - **Política L4 `geometry_bind_memo=off|on|verify`** (`policy.h`, `env-switches.md`): `on` padrão no `dev`; `verify` roda o caminho normal em todo hit e verifica `binding == resolved` (Update) e `no_upload && !dirty` (Sync), contando `verify_mismatches` e logando com `LogBudget`.
     - **Contadores (`BackStats::Enabled()`):** `update_hits`, `update_misses`, `sync_hits`, `sync_misses`, `verify_mismatches`.
   - **Teto previsto:** `~1,4–2,0 ms/f` em `E` (Base e Combo).
   - **Testes + mutantes (`frame-stats-harness`):** `geometry_binding_memo.h` + `WordManager::dirty_gen` — hit/miss por `binding_epoch`, `map_generation` instável ou alterado, `address_space_id`, `enable`, `dirty_gen` subindo em `CPU`/`CachedCPU`/`FlushCachedWrites`, e mutantes correspondentes.

3. **`PD2-E5-I1` — `AccelerateInlineToMemory` em `E` sem `CatchUpRender` para páginas `AllQuiet` (`vk_rasterizer.cpp`):**
   - **Alvo medido:** `AccelerateInlineToMemory` = **`2,26 ms/f`** no Combo contra `0,87 ms/f` na Base (`~1,4 ms/f` puros de `CatchUpRender(BlitCopy)` / `Park`), porque `vk_rasterizer.cpp:3559` drena `R` incondicionalmente antes mesmo de testar `QuietPages::AllQuiet`.
   - **Mecanismo (reaproveita `QuietPages` + `GuardStreamWrite` já aprovados):**
     - Em `RasterizerVulkan::AccelerateInlineToMemory`:
       - Se `render_thread_on`: primeiro resolve `cpu_addr = gpu_memory->GpuToCpuAddress(address)` e checa `quiet_pages != nullptr && defer == 0 && !quiet_stats && cpu_addr && quiet_pages->AllQuiet(*cpu_addr, copy_size) && !pipeline_cache.HasPendingRemovals()`.
       - Se verdadeiro: chama **`GuardStreamWrite(*gpu_memory, address, copy_size)`** (`vk_rasterizer.cpp:1456` — já testa `AnyPostedUse` para pools/queries/RTs + `pipeline_cache.AnyEntryOnPages` + `GuardStable` e só drena se houver colisão, caso contrário carimba `StampWrite`), faz `NoteUnifiedMemoryWrite` + `gpu_memory->WriteBlockUnsafe(address, memory.data(), copy_size)`, conta `inline_quiet_ahead` (sob `BackStats::Enabled()`) e retorna **sem `CatchUpRender(BlitCopy)`**!
       - Em qualquer outro caso (não-quiet, `defer != 0`, `quiet_stats`, `!cpu_addr`, ou `render_thread=off`): executa `CatchUpRender(BlitCopy)` e o caminho completo exatamente como antes.
     - **Segurança:** se um pacote anterior em `R` ler uma página escrita por esse caminho, o verificador já existente `read ahead (declared leftover, process)` em `RenderPages` acusa no log (deve sair `0`).
   - **Teto previsto:** `~1,1–1,4 ms/f` de `Park` a menos em `E` no Combo.
   - **Testes + mutantes (`frame-stats-harness`):** helper puro de decisão de elegibilidade (`InlineQuietDecision`: `render_thread_on`, `has_cpu_addr`, `defer == 0`, `!quiet_stats`, `all_quiet`, `!pending_removals`) + mutantes garantindo que qualquer condição falsa cai no `CatchUpRender`.

**Bateria de validação Windows (sem rebuild agora em `46b9b80d`, e depois 1 rebuild para o Lote 2):**
- **Agora em `46b9b80d` (0 linhas de código, decide o Lote 3):**
  1. `combo` (`render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale`): 1 partida sem stats (FPS com `M1+B5` pela 1ª vez!) + 1 curta com `EDEN_BACK_THREAD_STATS=1` (lê `occl-lean candidates/s`, `park sleep by site`, `LendReason`).
  2. `base` + `gpu_thread_placement=pin` (teste SMT do Auditor, 1 partida com stats).
  3. *(Opcional, pedido do Revisor)* Fritchii v6.2 com `FRITCHII_ONEF=0` e `FRITCHII_ONEF_LEAN=0` + lista de switches ativos nos 55 FPS.
- **Critério de pronto do Lote 2 (1 rebuild Windows após `BC-U1`, `BC-G1`, `PD2-E5-I1`):**
  1. `base` + `uniform_stream_reuse=verify,geometry_bind_memo=verify` com stats: `verify_mismatches == 0` nos dois.
  2. `base` sem stats e com stats (`on`): queda medida de `back thread: busy` (ms/quadro) e `us per draw` contra `46b9b80d`.
  3. `combo` (`render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale`) sem stats e com stats: `read ahead == 0`, imagem idêntica ao exato, queda medida em `TryPostDraw` e `BlitCopy` `Park`, e FPS subindo rumo a **40–50+ FPS**.

**Porta do Lote 3 (desenhado somente com os números da bateria `46b9b80d` + Lote 2):**
- Se `occl-lean candidates/s` de `D1` for alto (>40% dos draws): **`OCCL_LEAN`** (sibling sem fragment shader para draws de oclusão sem escrita de cor/depth/discard/store — corta `E`, `R` e Base ao mesmo tempo).
- Se `LendDraw` (`1,39 ms/f`) ou `ResetCounter` (`0,59 ms/f`) continuarem no topo de `Park`: fechá-los (ex.: ampliar/postar o motivo real de `LendReason`).
- Se `E` ainda estiver >17 ms após Lote 2 + `OCCL_LEAN`: `CaptureHandles` memo (`HANDLE_PROG_KEEP`, `1,76 ms/f`), `KeyKeep` (`0,72 ms/f`), `StorageSyncMemo` (`0,63 ms/f`), e por fim `C3-E3` (plugagem 3D) + `LW-2` se `Finish` virar gargalo.

### 32.31 Parecer do desenho `32.30` (Lote 2) e do diff `46b9b80d..af5076fb` sobre `3093cd4d` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Com a recomendação do primeiro [D] sobre o `PD2-E5-I1`.

**Medidas novas que pesam no lote** (Windows, `46b9b80d`, logs `20261120-112315/112520/112720` e print do Fritchii):
- Combo com M1 e B5 (stats): ~25 FPS (39,6 ms), contra 20,5 do combo antigo e 24,06 da base com `pin`; `E caught R up`
  caiu de 28,9k/s para 5,6k/s, `macro_query_reads=stale` responde 29,9k leituras/s. A espera migrou: os catch-ups agora
  são `memory invalidate` 1.940/s (11,4 ms/s dormindo), `query` 1.758/s (3,2 ms/s), `lend draw` 461/s; `blit or copy`
  só 101/s.
- Fritchii v6.2 sem thread de render (`FRITCHII_ONEF=0`, `ONEF_LEAN=0`): 41 FPS (24,4 ms), Back 23,0, Front 24,2,
  "Limited by front". O back dele faz o preparo inteiro em ~23 ms contra ~32,6 ms aqui (base com `pin`): os dois
  caminhos da Rodada 11 valem (~10 ms de preparo mais barato, e 41 → 55 FPS pela thread de render).

- **[D] PD2-E5-I1-D1 (alvo envelhecido):** o alvo (~1,4 ms/quadro de `Park` em `AccelerateInlineToMemory`) vem do perfil
  de antes do M1. Depois dele, `blit or copy` tem 101 catch-ups/s e não aparece no sono por site; o maior bloco é
  `memory invalidate` (1.940/s, 11,4 ms/s). Recomendo trocar o I1 por um item sobre o `MemoryInvalidate` (quem chama:
  `OnCPUWrite`, `UnmapMemory`, `ModifyGPUMemory`, `InvalidateRegion`) antes de codar; codado como está, o ganho tende a
  zero.
- **[D] BC-G1-D1 (ganho menor que o previsto):** o `WordManager` já pula a varredura quando o gerenciador inteiro está
  limpo (`cpu_hint`, `word_manager.h:217`). O `SyncMemo` só ganha quando o gerenciador tem bits sujos fora da faixa do
  binding. O teto de 1,4–2,0 ms/quadro vale como hipótese; os contadores `sync_hits`/`update_hits` decidem.
- **[D] BC-U1-D1:** o reuso entra no ramo que hoje lê o guest e copia para o stream (`buffer_cache.h:1302-1334`), que já
  lê a memória do guest em todos os casos; comparar e reaproveitar é equivalente. Fora do diff: com
  `needs_alignment_stream`, esse ramo copia do guest mesmo com a faixa modificada pela GPU (dado velho), preexistente.
  O caminho das tabelas raiz nativas (`IsBank`, `:1252-1281`) copia toda vez também e cabe no mesmo reuso.
- **[D] BC-U1-D2:** `StreamEpoch = CurrentTick()` está certo pelo carimbo preguiçoso do stream buffer (a região de um tick
  é marcada com o tick atual ou um posterior, `vk_staging_buffer_pool.cpp` `TryGetStreamBuffer`); conservador.
- **Diff `46b9b80d..af5076fb`:** `OnPoll` com `op` e sem `Wait` para `AcquireEqual` está como 32.28 pediu e já rodou no
  Windows sem travar; a parte pura do C3-E3 não é chamada no fluxo (plugagem pausada). Nada a apontar.

Conferido: `BindHostGraphicsUniformBuffer` (`buffer_cache.h:1250-1335`); os únicos pontos que acendem bits de CPU no
`WordManager` são `ChangeRegionState` (`:158-162`) e `FlushCachedWrites` (`:345`), e `ForEachModifiedRange` só apaga
(`:213-250`); no Fritchii, `UniformStreamReuseEnabled` vem ligado por padrão (`uniform_stream_reuse.h:39-44`).
**Rodou:** leitura do desenho, do código e dos 3 logs novos. **Não rodou:** harness, mutantes, `msvc-check` (desenho sem
diff; o diff opcional foi relatado com contagem pelo codador).

### 32.32 Evidências medidas (`46b9b80d` + Fritchii `ONEF=0`, 2026-11-20; `vibeden-logs-20261120-112743.zip`)

Partidas na mesma cena (Ocarina, sacada, 1×, SMAA, ScaleForce, `force_max_clock=false`):

| Braço | FPS | Quadro | `Back` (`E`) | `Render` (`R`) | `Front` | Evidência |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Vibeden Base (`pin=off`, `ff92267` `verify`) | 21,96 | 45,5 ms | 35,4 ms (`12,11 µs/draw`) | — | 48,8% drain | `20261120-083545` |
| Vibeden Base + `gpu_thread_placement=pin` | **24,06** (overlay 25) | **41,6 ms** | **32,6 ms** (`11,10 µs/draw`, **-8,3%**) | — | 41,7% drain | `20261120-112720` |
| Vibeden Combo + `M1 + B5` (sem stats / com stats) | **25** (avg 39,9 / 39,6 ms) | **39,6–39,9 ms** | **~30,5 ms** (`76,3%` busy) | **13,7 ms** (`34,6%` busy) | 36,3% drain | `20261120-112520` |
| Fritchii v6.2 `ONEF=0` (Clang 22.1.8, **sem** render thread) | **41** (`low 39`) | **24,4 ms** | **23,0 ms** | — | **24,2 ms** (`Limited by front`) | print `image_4.png` |
| Fritchii v6.2 `ONEF=1` (Clang 22.1.8, com render thread) | **55** | **18,7 ms** | **16,3 ms** | **16,7 ms** | **16,2 ms** | print anterior |

**Decisão após `32.31` + `32.32`:**
- **SMT confirmado (`gpu_thread_placement=pin`):** `-2,8 ms/quadro` na base (`35,4 → 32,6 ms`, `12,11 → 11,10 µs/draw`).
- **`M1` + `B5` validados com imagem limpa:** `memory flush` `17.383/s → 103/s` (-99,4%), `E caught R up` `-79%`, `read ahead = 0`, `handle misses = 0`.
- **Aceito `[D] PD2-E5-I1-D1`:** **pular `PD2-E5-I1`** (agora só `101/s` em `blit or copy`) e enfileirar já ao codador **`BC-U1` + `BC-G1`** (aprovados sem `[B]` em `32.31`), que atacam os `~9,6 ms/f` de diferença real do `Back` (Base e Combo). O próximo desenho ataca **`memory invalidate` (`1.940/s`, 78% do `park sleep`)** + o resto de `E`.

### 32.33 Relato: Lote 2, `BC-U1` e `BC-G1` (codador, 2026-11-20; `8174258c..2beb9d29`)

```text
Item: BC-U1, BC-G1 (PD2-E5-I1 pulado, [D] PD2-E5-I1-D1). Commits: `8174258c..2beb9d29` (2 commits de código). Relato: `draw-path-plan.md` 32.33.
Harnesses: frame-stats-harness: 446 casos / 661608 asserções, O2 + TSan + ASan/UBSan; policy-harness: 108 casos, O2 + ASan; memory-tracker-harness: 40 casos, O2 + ASan (+ TSan do espelho); back-stats-harness: 36 casos.
Mutações: uniform-stream-reuse 22 de 22; geometry-binding-memo 13 de 13; memory-tracker (dirty_gen e soma) 8 de 8; policy usr/gbm 7 de 7; controle 0 de N.
msvc-check: 11 arquivos, 9 checados, 2 parciais, 0 achados (sobre `691d52f1`; o commit 1 sobre `8174258c`: 10 checados, 0 achados).
Não compilou na nuvem: buffer_cache.h (templates), vk_buffer_cache.{h,cpp}, back_thread_stats.cpp fora do harness (só sintaxe pelo msvc-check).
Só o Windows confirma: `verify_mismatches == 0` nos dois, queda de `UpdateGraphicsBuffers`/`BindHostGraphicsUniformBuffer` e as linhas novas.
Custo esperado: por draw no caminho de UBO rápido (um memcmp até 4 KiB) e por binding de geometria (uma chave; a soma de gerações por 4 MiB de faixa); nada com `off`.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- `BC-U1`: o reuso só entra quando as sondas de estatística que leem os bytes da cópia (`Descriptors`/`Storage` nível full) estão desligadas; elas mantêm o caminho antigo (contado como `bound directly`). `verify` compara a cópia reusada **como a GPU a lê** (`StreamUniformRef::mapped`) com os bytes do guest e liga como `off`. O caminho `IsBank` (`[D] BC-U1-D1`) ficou de fora. Um miss troca a entrada privada deslocada para o par 2-way (sem cópia).
- `BC-G1`: `dirty_gen` vem de um contador global (`next_dirty_generation`) e sobe também quando um gerenciador do pool ganha nova região (`GetNewManager`): uma soma só cresce, nunca repete. `UpdateVertexBuffer` com `enable == 0` devolve nulo antes de traduzir. A chave do índice usa o tamanho do draw (`count + first`). Só o caminho otimizado de vértices (desktop) usa o `SyncMemo`; o de Android fica como estava.
- Deixa (`[D] BC-G1-D1`): o ganho do `SyncMemo` depende de o gerenciador ter bits sujos fora da faixa; `sync_hits` decide.

### 32.34 Parecer do diff do Lote 2 (`BC-U1` `691d52f1`, `BC-G1` `2beb9d29`) sobre `a4dca5c5` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Vai ao Windows com `verify` primeiro (critério de 32.30).

- **[D] BC-U1-D3:** o tempo de vida pelo tick vale também quando o `Request` cai fora do stream buffer: a entrada de
  staging é carimbada com o tick atual e só é reaproveitada com `IsFree(tick)`, falso no próprio tick
  (`vk_staging_buffer_pool.cpp` `TryGetReservedBuffer`). Ficou implícito no relato; uma linha no comentário de
  `StreamEpoch` evita a dúvida.
- **[D] BC-G1-D2:** `SynchronizeGeometry` lê `Settings::IsGPULevelHigh()` em todo binding de geometria; a precisão pode
  mudar com o jogo rodando, então ler a cada chamada está certo, mas é uma leitura por slot e por draw. Medir com o
  resto.
- **[D] BC-G1-D3:** a exatidão do `SyncMemo` depende de toda escrita que acende bit de CPU no `WordManager` passar por
  `ChangeRegionState(CPU|CachedCPU, true)` ou `FlushCachedWrites` (conferido em `word_manager.h`). Um caminho futuro que
  escreva nas palavras de CPU por fora quebra o memo em silêncio; um `static_assert` ou um comentário no `Span(Type::CPU)`
  mutável ajuda. O `verify` é a prova em jogo.
- **Fora do diff:** nada.

Conferido no código:
- **BC-U1:** o reuso entra depois de o ramo marcar o binding como rápido (`buffer_cache.h:1357-1363`), só no caminho
  que hoje copia do guest para o stream; o acerto chama `RebindStreamUniform`, que repete o `AddBuffer` de
  `BindMappedUniformBuffer` (`vk_buffer_cache.h:181-189`) com o mesmo buffer, offset e tamanho; no erro, o que é
  comparado é o que vai para o stream; `verify` liga como `off` no acerto e compara a cópia como a GPU a lê.
- **BC-G1:** a chave de `UpdateIndexBuffer`/`UpdateVertexBuffer` cobre todas as entradas da tradução (geração do
  mapeamento lida antes, espaço de endereço, faixa, tamanho, `binding_epoch`); o memo só é gravado se a geração não mudou
  durante a tradução, e o `binding_epoch` é relido depois do `FindBuffer` (que pode criar buffer); o `SyncMemo` usa
  `buffer_id`, `binding_epoch` e a soma de gerações, e só grava se nenhuma geração subiu durante o próprio sync.
- **`dirty_gen`:** contador global, nunca repete (inclusive para gerenciador reaproveitado, `RaiseDirtyGeneration` em
  `GetNewManager`); `DirtyGenerationSum` não cria gerenciador e recusa faixa sem gerenciador ou acima de 64 MiB.

**Rodou:** leitura do diff. **Não rodou:** harness, mutantes, `msvc-check` (relatados em 32.33 com contagem, sem
divergência); compilação MSVC dos templates e do runtime Vulkan; Windows.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.

