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

### 32.40 Fechamento corrigido do Lote 3 para o codador (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`) e desenho próprio de `LW-2` para o revisor (planejador, 2026-11-20; sobre `f553dcc0`)

**1. Correções de `32.39` incorporadas no pedido ao codador (`docs/inbox/coder.md`, 4 commits aprovados):**

1. **`BC-U1-R` (fecha `BC-U1-R-B1`, 1 efeito único: só a reversão do padrão para `off`):**
   - Alterar apenas `default_mode = 0` (`off`) para `uniform_stream_reuse` em `src/core/policy_registry.h`, `src/core/policy.cpp`, `tools/policy-harness/mutants.py` e `docs/env-switches.md`.
   - **Sem nenhum código extra em `buffer_cache.h` ou `uniform_stream_reuse.h`**: o `verify` existente (`ref.mapped`) permanece intacto para provar a cópia que a GPU lê; o bypass antes da leitura (`ARGON-D1`) fica fora deste lote.

2. **`PD2-E5-G1` (aprovado em `32.37` e `32.39` como está):**
   - Fast-path de 1 página de 4 KiB (`(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE`) em `RasterizerVulkan::GuardStreamWrite` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:1456-1508`): 1 única tradução `memory.GpuToCpuAddress(address)`, `posted.marks.AnyPostedUse(*device_address, size)` e `NeedShaderPageCheck(quiet_pages != nullptr && quiet_pages->AllQuiet(*device_address, size), pipeline_cache.HasPendingRemovals())` antes de `pipeline_cache.AnyEntryOnPages` (também no loop multi-página); se `RP::GuardStable` e `!hit`, chama `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` reutilizando `*device_address`.
   - Helper puro `NeedShaderPageCheck` em `src/video_core/render_pages.h` + testes e mutantes no `frame-stats-harness`.

3. **`PD2-E5-I2` (fecha `I2-B1`: alcance novo exclusivamente em `RasterizerVulkan::OnCachedWrites`):**
   - Remover `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache()` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:3279`).
   - Em `RasterizerVulkan::OnCachedWrites(std::span<const std::pair<DAddr, u64>> writes)` (`vk_rasterizer.cpp:3111-3112`) — único caminho chamado por `GPU::Impl::InvalidateGPUCache()` (`src/video_core/gpu.cpp:259,264`, sempre na thread `E` ou com `E` drenada após `if (cached_writes.empty()) return;` na linha `:221`) — trocar `CatchUpRenderUnlessGuarded();` por:
     ```cpp
     if (writes.empty()) {
         return;
     }
     CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate);
     ```
   - **Não tocar** `OnCacheInvalidation` (`:3215`, chamado por `gpu_thread.cpp:162,176` direto da thread da CPU do jogo e por `gpu.cpp:434` logo após `FlushRegion` `:433` que já alcança `R`) nem `OnCachedWrite` (`:3239`).

4. **`BC-S1` (aprovado em `32.37` e `32.39`, com `BC-S1-D1` fechado: `Forget` quando `sync_rest_size != 0`):**
   - Em `src/video_core/buffer_cache/geometry_binding_memo.h`, parametrizar `SyncMemo<std::size_t N = NumSlots>` e definir `inline constexpr std::size_t NumStorageSlots = 6 * 16;` (96 slots: 5 estágios gráficos + 1 compute × 16).
   - Em `BufferCache<P>` (`buffer_cache_base.h`, `buffer_cache.h`), adicionar `GeometryBindingMemo::SyncMemo<GeometryBindingMemo::NumStorageSlots> storage_sync_memo;`, limpo nos mesmos sítios de `geometry_sync_memo` (`BindChannel`, `Clear`).
   - Em `BufferCache<P>::SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer, const Binding& binding, bool is_written, bool needs_sync)` (`buffer_cache.h:2778`, recebendo `storage_slot = stage * 16 + index`, com `stage = 5` no compute):
     - `PlanNativeStorageUse`, `buffer.MarkUsage`, `MarkWrittenBuffer` e `NoteGpuReach` continuam rodando sempre.
     - Quando `use.sync_rest_size != 0`: executa ambos os `SynchronizeBuffer` (`use.sync_now` e `use.sync_rest_size`) e chama **`storage_sync_memo.Forget(storage_slot)`** (`BC-S1-D1`).
     - Quando `use.sync_rest_size == 0`: aplica o mesmo protocolo `geometry_memo_mode` (`Off`/`On`/`Verify`, desativado se `Settings::IsGPULevelHigh()`) de `SynchronizeGeometry` (`buffer_cache.h:2209-2251`) sobre `SynchronizeBuffer(buffer, binding.device_addr, use.sync_now)` usando `storage_sync_memo` no slot `storage_slot`.
   - Testes e mutantes no `frame-stats-harness` (`geometry_binding_memo.cpp`, `geometry-binding-memo-mutants.py`).

---

**2. Desenho próprio em rodada única — `LW-2`: cópia na hora do produtor para páginas de command list escritas pela GPU (`gpu-produced-data-plan.md` 15.48 item 2; fecha `LW-2-B1` itens 1 a 4; classe: contrato; para revisão em `docs/inbox/reviewer.md`):**

- **Problema e teto medido:** na sacada do Ocarina (`20261120-083545`, `112520`), `TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList` executa **158–179 `runtime.Finish()`/s (`67–72 ms/s` = `~2,8 ms/quadro`)** com Front, `E` e GPU parados juntos. A referência (`xFritchx` `dbd3d091`, `buffer_cache.h:8145-8350`, `vk_rasterizer.cpp:4730,4819,5774,6070,6200,6661,10726`, `vk_buffer_cache.cpp:656-710`) elimina o `Finish()` gravando cópias de 4 KiB das páginas de lista conhecidas logo após o compute dispatch ou `DMACopy` que as escreve e submetendo esse comando (`scheduler.Flush()`), de modo que a frente espera apenas a conclusão daquele tick já submetido.

- **Fechamento das 4 lacunas de contrato de `LW-2-B1` + protocolos `CL-B3` e `CL-B4`:**

  1. **Quem grava a cópia e como `render_thread=on` e draws são tratados (`LW-2-B1` item 1):**
     - **Apenas `DispatchCompute` e `AccelerateDMA::BufferCopy` (`DMACopy`) coletam e gravam cópias de produtor (`collect_list_copies = true`).**
       - Em `RasterizerVulkan::DispatchCompute` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:2536`), a primeira linha já é `CatchUpRender(CatchUpSite::DispatchCompute)`: `R` está 100% alcançada e ociosa, e o dispatch é gravado por `E` diretamente no `scheduler`.
       - Em `AccelerateDMA::BufferCopy` (`vk_rasterizer.cpp:3769`), o método roda em `E`; antes de gravar `CopyBuffer` no `scheduler`, `Scheduler::RecordWithUploadBuffer` (`vk_scheduler.h:196`) passa por `SCHEDULER_BUFFER_COMMANDS_GATE` (`GateOnEngine`, `vk_rasterizer.cpp:1383`), que alcança `R` (`WaitPlayed(Posted())`) e drena `buffer_cache.runtime.FlushPending` antes de gravar o DMA.
     - **Escritas de draw (`collect_list_copies == false`):**
       - Quando `MarkWrittenBuffer` (`buffer_cache.h:2387`) roda fora de `DispatchCompute`/`DMACopy` (isto é, durante o lado dos buffers de um draw em `E` sob `render_thread=on`, ou num draw em `R`/`E`) e toca uma página inscrita em `gpu_written_registry.IsListPage(page)`:
       - Em vez de gravar uma cópia (que sairia antes do draw de `R`!), `NoteGpuWrite` marca a página no mapa `list_page_copies` como **`draw_dirty = true`** (invalida qualquer cópia de produtor anterior daquela página e incrementa `page_entry.writes`).
       - Quando a frente tenta usar cópias do produtor para uma entrada ou snapshot e encontra qualquer página com `draw_dirty == true` (ou sem cópia válida que cubra `copy_writes == writes`), **recusa o caminho rápido e cai no caminho exato existente** (`split.Drain` → `CatchUpRender(MemoryFlush)` → `InvalidateGPUCache` → `DownloadMemory`), que drena `E` e `R`, baixa os bytes atuais e limpa `draw_dirty = false` (`synced_writes = writes`).
       - Isto é idêntico à distinção `entry.draw_written` do Fritchii (`xFritchx/src/video_core/buffer_cache/buffer_cache.h:8157-8163`), com a vantagem de ser por episódio (`draw_dirty` limpa após o flush exato) em vez de desabilitar a página para sempre.

  2. **Submissão em `E` e espera da frente sem tocar `scheduler.Wait` nem `Flush` (`LW-2-B1` item 2):**
     - Ao final de `RasterizerVulkan::DispatchCompute` (após `cmdbuf.Dispatch` / `cmdbuf.DispatchIndirect` e após `FlushStorageWrites()` do `SCOPE_EXIT`, ainda sob `buffer_cache.mutex` ou logo antes de soltá-lo, com `R` parada) e ao final de `AccelerateDMA::BufferCopy`:
       - Se `buffer_cache.RecordListedPageCopies()` gravou ao menos uma cópia:
         - `RecordListedPageCopies()` lê `const u64 copy_tick = runtime.CurrentTick();` (o tick do command chunk aberto onde o dispatch/DMA e o `CopyBuffer` da página acabaram de ser gravados), carimba `entry.copy_tick = copy_tick` em cada página copiada, e retorna `true`.
         - O chamador em `E` (`DispatchCompute` / `BufferCopy`) chama imediatamente **`scheduler.Flush()`** (em `E`, com `R` parada!).
         - Verificado em `Scheduler::Flush` (`vk_scheduler.cpp:68-78`) e `SubmitExecution`: `Flush()` fecha o chunk do `copy_tick`, empurra o trabalho para a `work_queue` do `VulkanWorker` e avança `master_semaphore->NextTick()` (`current_tick` passa a ser `copy_tick + 1`).
     - **Como a frente espera (`runtime.WaitSubmittedTick(u64 tick)`):**
       - Como `E` já chamou `scheduler.Flush()` **antes** de encerrar o método `DispatchCompute`/`BufferCopy` no anel do `GpuSplit`, e a frente espera `E` consumir até o corte (`split.WaitListCut()`, veja item 4 abaixo) **antes** de consultar `list_page_copies`, o `copy_tick` **já está garantidamente fechado e enfileirado no `VulkanWorker`** (`copy_tick < master_semaphore->CurrentTick()`).
       - A frente chama apenas `master_semaphore->Wait(copy_tick)` (exposto via `rasterizer->WaitSubmittedListCopyTick(u64 tick)` → `scheduler.MasterSemaphore().Wait(tick)`):
         - **Zero chamada a `scheduler.Wait(tick)`**, **zero protocolo de `capped_ticks`**, **zero `scheduler.Flush()` na frente**, **zero acesso ao `chunk` aberto de `E`/`R`**! `MasterSemaphore::Wait(tick)` (`vk_master_semaphore.h:55`) é thread-safe (`wait_mutex`/`wait_cv` ou `vkWaitSemaphores` no timeline semaphore) e já é usado por outras threads fora de `E`/`R`.
         - Guarda defensiva: se por qualquer razão `tick >= master_semaphore->CurrentTick()` (nunca deve ocorrer após `WaitListCut`; se ocorrer, conta erro de saúde/log e retorna `false`), a frente cai imediatamente no fallback exato com `split.Drain()`.

  3. **Escritas da CPU e caches sem dreno na frente (`LW-2-B1` item 3 e `CL-B2`):**
     - **A frente NUNCA chama `InvalidateGPUCache()`, `RegisterGpuWrittenListPages()` nem toma `buffer_cache.mutex` sem `split.Drain()`!**
     - Como lidamos com páginas novas e escritas da CPU (seguradas ou diretas) sem tocar os caches na frente:
       - **Páginas novas:** se qualquer página da entrada ainda não está inscrita em `list_pages` (1ª vez que a página é lida como command list), ela não tem entrada em `list_page_copies` → a consulta `TryReadFromProducerCopies` retorna `std::nullopt`, e a frente executa o caminho exato existente (`split.Drain()` → `TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList`), que registra a página sob `buffer_cache.mutex` com `E` drenada!
       - **Escritas da CPU sobre páginas já inscritas em `list_pages`:**
         - Pelo protocolo já implementado e aprovado em `15.44`, `15.59` e `15.69` (`RegisterGpuWrittenListPages` em `buffer_cache.h:2472-2478`): toda página registrada como `list_page` **tem seus bits removidos do `held_write_mirror` para sempre** (`held_write_mirror->ListPages(*chunk.device, chunk.size)`).
         - Além disso, toda escrita da CPU que atinge uma `list_page` passa por `OnCPUWrite` (`buffer_cache.h:254`, que chama `NoteCpuOverwriteNotice()`, e `CompleteCpuOverwrite()` / `CompleteGuestCpuWrite` em `core/memory.cpp` após o store, `15.69`) ou por `CachedWriteMemory`/`WriteMemory` (`NoteCpuWriteApplied` → `NoteCpuOverwrite()`).
         - Em ambos os pontos (`OnCPUWrite`, `NoteCpuWriteApplied` e `WriteMemory`), quando a faixa cruza uma `list_page`, além de incrementar `SessionCpuOverwriteGeneration()`, invalidamos a cópia do produtor daquela página em `list_page_copies` (`entry.cpu_overwritten = true` ou `++entry.writes` sob `list_copy_mutex`, e em `CompleteGuestCpuWrite` o incremento de `CpuOverwriteGeneration()` já acontece após o store).
         - Cada cópia de produtor em `list_page_copies` guarda a `u64 cpu_generation` (`CpuOverwriteGeneration()`) lida quando a cópia foi registrada. Se a CPU escreveu na página desde então (`CpuOverwriteGeneration() != copy_cpu_generation` ou `entry.cpu_overwritten` ou aviso segurado pendente), `TryReadFromProducerCopies` recusa o caminho sem dreno e **cai no caminho exato com `split.Drain()` + `InvalidateGPUCache()`**!
         - Resultado: no caso comum (99,9% dos cortes no Ocarina e no Bananza, onde a GPU escreve os comandos na página de lista e a CPU não reescreve a mesma página no mesmo quadro), a frente **não tem nenhum aviso segurado da CPU para aplicar naquela página** e compõe 100% da cópia do produtor + `submitted_bytes` (usando um snapshot da proveniência `gpu_written_words` da página salvo em `list_page_copies[page].gpu_words_bitset` sob `list_copy_mutex`). Se a CPU tocou na página, cai com segurança total no `split.Drain()` exato!

  4. **Posição do produtor (`CL-B3`), múltiplos buffers por página, não-coerência (`CL-B4`) e tempo de vida do staging (`LW-2-B1` item 4):**
     - **Qual contador do `E` diz "gravou até o produtor" (`CL-B3`):**
       - Pela regra já estabelecida e aprovada em `15.13` passo 1 e `15.59` (`LW-1`), todo produtor que alimenta um fetch de command list está ordenado antes da entrada por uma espera de nível de host (o bit `sync` da entrada = `NoteListCut()`, que grava `cut_target = write_position`, ou um acquire que chama `NoteQueuedRelease(position)` atualizando `cut_target` em `gpu_split.h:212`).
       - Antes mesmo de entrar em `ProcessGpuWrittenEntry`, `DmaPusher::Step` **já chama `split.WaitListCut()`** (`gpu_split.h:284`), que bloqueia a frente até `consumed >= cut_target` (com `memory_order_acquire` pareado com o `StoreConsumed` `seq_cst` de `E` após executar cada entrada do anel)!
       - Além disso, para cobrir qualquer produtor enviado *depois* do último `cut_target` (ex.: quando o jogo usa `WaitForIdle` ou semáforo sem bit `sync` na entrada), `GpuSplit` já mantém `last_compute_entry` (`gpu_split.h:440`); estendemos para `u64 last_list_producer_position` em `GpuSplit` (atualizado na frente ao enviar `KeplerCompute` ou `MaxwellDMA::Launch`). Antes de consultar `list_page_copies`, a frente chama **`split.WaitUntil(split.LastListProducerPosition(), BackStats::DrainGpuWrittenList)`** (`gpu_split.h:260` — método que **já existe** no código!).
       - Assim que `WaitUntil` retorna, `E` já executou todos os dispatches e DMAs enviados até ali, já gravou `RecordListedPageCopies()` e já chamou `scheduler.Flush()`.
       - No `GpuSplit::Stop(bool session_end)` (`gpu_split.cpp:175`), `E` já foi `join()`ed; limpamos `list_page_copies` e devolvemos os stagings ao pool antes de reiniciar ou encerrar a sessão (`CL-B3`).
     - **Página que atravessa mais de um buffer no `BufferCache`:**
       - Em `RecordListedPageCopies()`, para cada página `page_addr` (`4096 B`) em `pending_list_page_copies`:
         - Aloca um único `StagingBufferRef staging = runtime.DownloadStagingBuffer(4096, true);`.
         - Percorre `ForEachBufferInRange(page_addr, 4096, [&](BufferId, Buffer& buffer) { ... })`: para cada buffer que cobre um sub-intervalo `[begin, end)` da página (`begin = max(page_addr, buffer.CpuAddr())`, `end = min(page_addr + 4096, buffer.CpuAddr() + buffer.SizeBytes())`), grava `runtime.CopyBuffer(staging.buffer, buffer, copy_piece, true)` no offset `staging.offset + (begin - page_addr)` e marca os bits correspondentes em `covered_words` (`std::bitset<1024>`).
         - Só publica a cópia como completa se todos os `gpu_written_words` da página naquele momento estão cobertos por `covered_words` (caso contrário, marca `complete = false` e a frente cai no dreno exato).
     - **Invalidação de staging não-coerente (`CL-B4`):**
       - `StagingBufferRef` já carrega `VideoCommon::InvalidateDescriptor<VkDeviceMemory> invalidate` imutável (`vk_staging_buffer_pool.h:34-36`), e `StagingBufferPool::Invalidate(const StagingBufferRef& ref)` (`:58-59`) é **thread-safe por construção** ("touches no pool or allocator state... Coherent: nothing; not coherent: `vkInvalidateMappedMemoryRanges` on the descriptor's range").
       - Na frente, após `WaitSubmittedListCopyTick(entry.copy_tick)` concluir e sob `list_copy_mutex` (ou copiando para o `ListSnapshot` sob `list_copy_mutex` após o wait), a frente chama `runtime.InvalidateStaging(entry.staging)` antes de ler `entry.staging.mapped_span`! Isso cumpre 100% do contrato `7.7` / `CL-B4` sem tocar no `StagingBufferPool`.
     - **Vida e liberação do `StagingBufferRef` adiado (`deferred = true`):**
       - Quem aloca e quem libera é **exclusivamente `E`**, sob `buffer_cache.mutex`:
         - Quando `E` substitui `entry.staging` por uma cópia mais nova em `RecordListedPageCopies()` (ou invalida em `Clear`/`DeleteBuffer`), `E` move o `{old_tick, old_staging}` para `retired_list_copies` (`std::vector<std::pair<u64, StagingBufferRef>>` em `BufferCache`).
         - Como a frente lê `entry.staging.mapped_span` segurando `list_copy_mutex` (apenas um `memcpy` de ≤ 4 KiB para o `ListSnapshot` da frente *depois* que `WaitSubmittedListCopyTick` já terminou fora do lock), e `E` também toma `list_copy_mutex` ao substituir `entry.staging`, **nenhum leitor da frente pode estar lendo um `old_staging` que foi movido para `retired_list_copies`**!
         - Em `RecordListedPageCopies()` e em `BufferCache::TickFrame()` (`buffer_cache.h:188`), `E` varre `retired_list_copies` e, para cada entrada com `runtime.IsFree(retired.first)` (que usa `capped_ticks` se `render_thread=on`), chama `runtime.FreeDeferredStagingBuffer(retired.second)` e remove do vetor. No destrutor / `Clear`, libera todas.

- **Fluxo resumido na frente (`DmaPusher::ProcessGpuWrittenEntry` em `dma_pusher.cpp:470-560`):**
  1. Se o `list_snapshot` da frente já serve a entrada (`SnapshotReason::Use` da mesma época e `CpuOverwriteGeneration()`), compõe direto dele sem tocar em nada (0 ns de espera, como hoje em `LW-1c`).
  2. Quando o `list_snapshot` precisa ser renovado (ou em `ReadGpuWrittenList` por entrada):
     - Antes de chamar `split.Drain()`, a frente chama `split.WaitUntil(split.LastListProducerPosition(), BackStats::DrainGpuWrittenList)` e tenta `rasterizer->TryTakeGpuWrittenListSnapshotFromCopies(chunks, split.ListCutEpoch(), list_snapshot)` (ou `TryReadGpuWrittenListFromCopies`):
       - Verifica sob `list_copy_mutex` se todas as páginas com bits GPU-written conhecidas (para snapshot) ou da entrada (para entry) estão em `list_page_copies`, têm `complete && !draw_dirty && copy_writes == writes && cpu_generation == CpuOverwriteGeneration()`.
       - Coleta os `copy_tick` distintos que ainda não estão livres (`!master_semaphore.IsFree(tick)`), solta `list_copy_mutex`, chama `WaitSubmittedListCopyTick(tick)` para cada um (tipicamente 1 tick por corte!).
       - Re-adquire `list_copy_mutex`, reconfere que as entradas e `CpuOverwriteGeneration()` não mudaram durante a espera, chama `InvalidateStaging(entry.staging)` para cada página e constrói o `ListSnapshot` copiando apenas as faixas de `entry.gpu_words` de `entry.staging.mapped_span`!
     - Se qualquer página não estiver pronta em `list_page_copies` (1ª vez da página, escrita por draw, ou escrita pela CPU), retorna `false` e executa o caminho exato com `split.Drain()` logo abaixo, sem nenhuma perda de exatidão.
  3. **Verificação (`gpu_list_reads=verify`):** após compor pelo caminho rápido (`TryTakeGpuWrittenListSnapshotFromCopies`), executa também o caminho com `split.Drain()` + `DownloadMemory` e compara palavra por palavra (qualquer diferença incrementa `verify_mismatches` e loga erro com `LogBudget`; deve ser `0`).
- **Testes + mutantes (`gpu-written-lists-harness`):**
  - Produtor `DispatchCompute`/`DMACopy` gravando cópia de página `listed` (incluindo página que cruza 2 buffers) e submetendo `copy_tick`; frente compondo sem `Drain` e sem `Finish`, chamando `InvalidateStaging` no ramo não-coerente.
  - Escrita por draw (`collect_list_copies == false`) marcando `draw_dirty` → frente caindo no `Drain` exato e limpando `draw_dirty`.
  - Escrita da CPU (`OnCPUWrite` / `CompleteCpuOverwrite` / `CachedWriteMemory`) mudando `CpuOverwriteGeneration()` → frente recusando a cópia do produtor e caindo no `Drain` exato.
  - Aposentadoria de `StagingBufferRef` em `retired_list_copies` só liberando quando `IsFree(old_tick)` é verdadeiro.
  - Mutantes cobrindo cada uma das 4 condições (`draw_dirty`, `WaitSubmittedListCopyTick`, `InvalidateStaging`, `CpuOverwriteGeneration`, `IsFree` antes de `FreeDeferredStagingBuffer`).

### 32.42 Delta do desenho próprio de `LW-2`: fechamento de `LW2-B1`, `LW2-B2`, `LW2-D1` e `LW2-D2` (planejador, 2026-11-20; sobre `7e0e5d8e`; para revisão em `docs/inbox/reviewer.md`)

Delta estrito sobre `32.40` parte 2 após o parecer `32.41` (que fechou `LW-2-B1` itens 1–4). Fecha os dois `[B]` abertos e incorpora as duas `[D]`, sem alterar o Lote 3 em `docs/inbox/coder.md`.

- **Fecha `LW2-B1` (ponto único de mutação de conteúdo de buffer sobre páginas de lista):**
  - **Núcleo puro testável sem Vulkan:** `src/video_core/buffer_cache/list_page_copies.h` mantém a tabela `page_addr → Entry{writes, copy_writes, copy_tick, covered_words, complete, stale, staging}`, a lista `pending_pages` e `retired` (`std::vector<std::pair<u64, StagingHandle>>`), com operações `NoteMutation(addr, size, MutationKind)`, `RecordCopy(...)`, `CanUseCopy(page, gpu_words)` e `CollectRetireable(is_free)`.
  - **Ponto único em `BufferCache<P>`:** `NoteListPageBufferMutation(DAddr device_addr, u64 size, ListPageMutationKind kind)`, com saída rápida `if (!gpu_written_lists || !gpu_written_registry.MeetsListPages(device_addr, size)) return;` (bitset por página, sem lock nem alocação fora de páginas de lista).
  - **Cobertura completa de todos os caminhos que alteram conteúdo de buffer (verificado em `src/video_core/buffer_cache/buffer_cache.h`):**
    1. **`ProducerCopy`** (sobe `writes` e enfileira a página em `pending_pages` para `RecordListedPageCopies`): **apenas** em `MarkWrittenBuffer` (`buffer_cache.h:2387`) durante `RasterizerVulkan::DispatchCompute` (`vk_rasterizer.cpp:2535`, com `R` já parada por `CatchUpRender(DispatchCompute)` na linha `:2536`) e em `DMACopy` (`buffer_cache.h:342`) sobre **toda a faixa destino `(*cpu_dest_address, amount)`** (não apenas `tmp_intervals`, pois `CopyBuffer` `:401` sobrescreve o destino inteiro mesmo quando a origem é CPU) durante `AccelerateDMA::BufferCopy` (`vk_rasterizer.cpp:3769`).
    2. **`Invalidate`** (sobe `writes` e marca `stale = true`, recusando qualquer cópia anterior até novo `RecordListedPageCopies`): em **todos** os demais escritores de buffer:
       - `MarkWrittenBuffer` (`buffer_cache.h:2387`) com `collect_list_copies == false` (draws, transform feedback `:1715`, `ObtainCPUBuffer(MarkAsWritten)` `:472`, `DmaBufferImageCopy` download `vk_rasterizer.cpp:3792`);
       - `DMACopy` (`buffer_cache.h:342`) com `collect_list_copies == false`;
       - `DMAClear` (`buffer_cache.h:418`, quando `dest_dirty`);
       - `InlineMemoryImplementation` (`buffer_cache.h:3016`, único chamador de `UploadFlow::RunInlineMemory`, cobrindo `InlineMemory` `:2998` e o caminho inline de `CachedWriteMemory` `:244`);
       - `UploadMemory` (`buffer_cache.h:2877`, para cada `copy` em `copies` sobre `buffer.CpuAddr() + copy.dst_offset, copy.size`, cobrindo `MappedUploadMemory` e `ImmediateUploadMemory`);
       - `ObtainCPUBuffer` com `ObtainBufferOperation::DiscardWrite` (`buffer_cache.h:474`);
       - `WriteMemory` (`buffer_cache.h:202`) / `NoteCpuWriteApplied` (`buffer_cache.h:2429`);
       - `DeleteBuffer` / `Clear` (aposenta stagings pendentes da página e marca `stale = true` / limpa tabela).
  - **Submissão fora do lock (`PD2-E4-B2`):** em `DispatchCompute` e `AccelerateDMA::BufferCopy`, `RecordListedPageCopies()` roda sob `buffer_cache.mutex` (após `FlushStorageWrites()` no compute e após `DMACopy` no DMA) e retorna `bool needs_flush`; **`scheduler.Flush()` roda imediatamente após soltar `buffer_cache.mutex`** (fora de `CacheLockMark`, garantindo `e_wait_holding_lock == 0`).
  - **Backend trait:** condicionado a `if constexpr (USE_MEMORY_MAPS && !IS_OPENGL)` para preservar a instanciação de `BufferCache<P>` no OpenGL.

- **Fecha `LW2-B2` (visibilidade após `cut_target` — saída (a) exata, recomendada em `32.41`):**
  - **Mantém `split.Drain(BackStats::DrainGpuWrittenList)` em `DmaPusher::ProcessGpuWrittenEntry` (`dma_pusher.cpp:510`).** Com `E` drenada e `R` parada (`CatchUpRender(MemoryFlush)` em `vk_rasterizer.cpp:2791,2826`), todo escritor enviado antes da entrada (compute, DMA, draw, inline, clear, upload, CPU) já executou em ordem exata, `RegisterGpuWrittenListPages` + `gpu.InvalidateGPUCache()` rodam exatamente como hoje, não há corrida com `stale` nem relaxamento implícito, e **não se introduz `list_copy_mutex` nem `LastListProducerPosition` neste passo (a)**.
  - **Troca apenas `DownloadMemory` + `runtime.Finish()` dentro de `SnapshotGpuWrittenLists` (`buffer_cache.h:2510`) e `ReadGpuWrittenList` (`buffer_cache.h:2489`, quando `allow_producer_copies == true`):**
    1. Para cada página de lista que intersecta `gpu_modified_ranges`, verifica `list_page_copies.CanUseCopy(page, gpu_words)` (`complete && !stale && copy_writes == writes`) e coleta os `copy_tick` distintos das páginas elegíveis; as demais ficam marcadas para o fallback exato (`DownloadMemory`).
    2. Para cada `copy_tick` coletado, chama `runtime.WaitSubmittedListCopyTick(tick)` (em `vk_buffer_cache.cpp`, ao lado de `Wait`: confere `tick < scheduler.MasterSemaphore().CurrentTick()`, logando erro via `LogBudget` + saúde e retornando `false` para fallback se violar; caso contrário chama `scheduler.MasterSemaphore().Wait(tick)` sob `WaitOriginScope{BufferCache}` — **zero `scheduler.Wait`, zero `scheduler.Flush`, zero `runtime.Finish()`**).
    3. Para cada página servida por cópia, chama `runtime.InvalidateStaging(entry.staging)` (`CL-B4`: `vkInvalidateMappedMemoryRanges` se não-coerente, no-op se coerente) e o lambda `read_bytes` passado a `snapshot.Build` / `GpuWrittenList::Compose` lê diretamente de `entry.staging.mapped_span` **sem chamar `DownloadMemory` e sem alterar `gpu_modified_ranges`** (leituras de CPU futuras via `FlushRegion` continuam exatas). As páginas em fallback usam `DownloadMemory` + `device_memory.ReadBlockUnsafe` como hoje.
    4. **`gpu_list_reads=verify`:** no ramo de conferência (`ReadGpuWrittenList` quando `verify == true`), passa `allow_producer_copies = false`, provando palavra por palavra a composição via cópias do produtor contra o download exato (`DownloadMemory` + `Finish()`).
  - **Passo (b) (espera parcial sem `split.Drain()`):** adiado até (a) ser medida no Windows; só abre se (a) deixar sobra relevante de espera em `E`, como política declarada com regra explícita cobrindo todo escritor após `cut_target`.

- **Decisão das deixas (`LW2-D1`, `LW2-D2`):**
  - **`LW2-D1` (aceita):** adicionar em `BackStats::shared.gpu_lists` (`src/video_core/back_thread_stats.h`) os contadores `copy_flushes`, `copy_pages`, `copy_hits`, `copy_fallbacks_stale`, `copy_fallbacks_new`, `copy_fallbacks_incomplete` e `copy_wait_ticks`, impressos na linha de `GpuWrittenLists` (só quando `BackStats::Enabled()`).
  - **`LW2-D2` (aceita, critério de pronto no Windows):** no Ocarina (sacada), conferir `gpu_list_reads=verify` com 0 mismatches; medir quanto dos 67–72 ms/s de `Finish()` virou `copy_wait_ms` (`WaitSubmittedListCopyTick`), qual a economia líquida em ms/quadro e a taxa de `copy_flushes/s` (`pages/flush`).

- **Testes + mutantes (`tools/gpu-written-lists-harness`, `src/tests/video_core/gpu_written_list.cpp`):**
  - **Um teste por caminho de mutação (`LW2-B1`)** sobre `list_page_copies.h`: `ProducerCopy` (compute + DMA incluindo página em 2 buffers), `Invalidate` por draw (`MarkWrittenBuffer` fora de compute), `DMAClear`, `InlineMemory`, `UploadMemory`, `DiscardWrite`, `WriteMemory`/CPU e `DeleteBuffer`/`Clear`.
  - Testes de `CanUseCopy` (`complete`, `!stale`, `copy_writes == writes`, cobertura parcial de `gpu_words`), `InvalidateStaging` no ramo não-coerente, guarda `tick >= CurrentTick()`, e aposentadoria em `retired` só quando `IsFree(old_tick)`.
  - Mutantes cobrindo cada caminho e guarda (0 sobreviventes).

### 32.43 Parecer do delta `32.42` (`LW-2`) sobre `1a103734` (revisor, 2026-11-20)

**Veredito:** aprovado; o `LW-2` (passo a) vai ao codador depois do lote de 4. [B] abertos: nenhum.

- **LW2-B1 fechado:** os escritores listados conferem no código: `WriteMemory` (`buffer_cache.h:202`), o inline de
  `CachedWriteMemory` (:244), `DMACopy` (:342; o destino inteiro é o certo, porque `CopyBuffer` sobrescreve tudo),
  `DMAClear` (:418), `DiscardWrite` (:474), `UploadMemory` (:2877) e `InlineMemoryImplementation` (:3016, único
  chamador de `RunInlineMemory`). A junção de buffers (`ClearBuffer` do buffer novo, :2711, e as cópias da junção) não
  muda conteúdo e cai em `DeleteBuffer` → `stale`, o que é conservador.
- **LW2-B2 fechado pela saída (a):** com o `Drain` mantido, todo escritor já rodou, e a troca é só de `DownloadMemory`
  + `Finish` pela cópia + espera do tick. A guarda `tick < CurrentTick()` vale porque o `Flush` do produtor roda no E
  antes de o dreno voltar.
- **LW2-D1/D2:** aceitos como escritos.

**[D]**
- **LW2-D3 (`verify`):** o `verify` do corte (`dma_pusher.cpp`, `snapshot_composed = verify`) compõe a foto e confere
  contra `ReadGpuWrittenList`. Com `allow_producer_copies = false` nesse ramo, a foto (por cópias) é que fica provada
  contra o download exato. O relato diz isso com a contagem dos dois lados.
- **LW2-D4 (espera com trava):** a espera do tick roda dentro de `SnapshotGpuWrittenLists`, com `buffer_cache.mutex`
  segurado, como o `Finish` de hoje. Com E drenado e R parado não há quem disputar, mas conta em `e_wait_holding_lock` ou
  na linha de esperas; o relato separa isso.
- **LW2-D5 (taxa de acerto):** o `Invalidate` por `UploadMemory`/`WriteMemory` é conservador: só um produtor novo limpa
  o `stale`. Separe `copy_fallbacks_stale` pelo `MutationKind`, para ver se upload de CPU derruba o acerto no Ocarina.

**Rodou:** leitura de 32.42 e do código citado (`1a103734`). **Não rodou:** nada além disso.

### 32.44 Fechamento de `BC-S1` (288 slots) e despacho de `LW-2` (passo a) ao codador (planejador, 2026-11-20; sobre `2791d66`)

- **Desbloqueio de `BC-S1` (parada do codador sobre tamanho de `storage_sync_memo` e `Clear`):**
  - **Tamanho exato sem colisão (`AGENTS.md` 5.1):** em `src/video_core/buffer_cache/geometry_binding_memo.h`, definir `NumGraphicsStorageStages = 5`, `GraphicsStorageSlotsPerStage = 32`, `ComputeStorageSlots = 128`, `ComputeStorageSlotBase = 160` e **`NumStorageSlots = 288`** (`5 * 32 + 128`, ~11,8 KiB, cobrindo 100% dos estágios gráficos e 100% do compute sem corte); adicionar `static_assert`s em `src/video_core/buffer_cache/buffer_cache_base.h` ligando as 3 constantes a `NUM_STAGES`, `NUM_STORAGE_BUFFERS` (`:76`) e `NUM_COMPUTE_STORAGE_BUFFERS` (`:80`), mais guarda `if (slot >= N)` em `SyncMemo<N>::Clean`/`Store`/`Forget`.
  - **Chamadores e assinatura:** `SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer, const Binding& binding, bool is_written, bool needs_sync)` (`buffer_cache_base.h`, `buffer_cache.h:2778`); em `BindHostGraphicsStorageBuffers` (`:1785`) passar `stage * NUM_STORAGE_BUFFERS + index`; em `BindHostComputeStorageBuffers` (`:1937`) passar `VideoCommon::GeometryBindingMemo::ComputeStorageSlotBase + index`.
  - **Sem `Clear()` extra:** confirmado no código que `geometry_sync_memo` usa apenas `Clean`/`Store`/`Forget` (invalidado por `binding_epoch` e `dirty_sum` na `SyncKey`); `storage_sync_memo` segue o mesmo modelo, sem chamadas a `Clear()`.
- **Despacho de `LW-2` (passo a, aprovado em `32.43` com 0 `[B]` e 3 `[D]` decididos):**
  - **`LW2-D3` (aceita):** no relato e na linha de `verify`, registrar as contagens de ambos os lados (composição via cópias do produtor vs. download exato `allow_producer_copies = false`).
  - **`LW2-D4` (aceita):** separar no relato/estatística a espera de `WaitSubmittedListCopyTick` sob `buffer_cache.mutex` (com `E` drenado e `R` parada) dos demais waits/alarmes.
  - **`LW2-D5` (aceita):** quebrar `copy_fallbacks_stale` por `MutationKind` (draw, inline, clear, upload, cpu, delete) para medir no Ocarina se `UploadMemory`/`WriteMemory` derruba o acerto.

### 32.45 Parecer do diff do Lote 3 e do núcleo de `LW-2` (`48ad1f1..b53bc46`) (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Vai ao Windows (Base+`pin` e combo, critério de 32.36) com o lote de 4;
o núcleo do LW-2 espera a integração.

- **`8bc18b2` (BC-U1-R):** fiel. Só o padrão (`policy_registry.h`, `kEntries` 1 → 0), descrição, teste e mutante; o
  `verify` antigo (`ref.mapped`) ficou intacto.
- **`e066978` (PD2-E5-G1):** fiel e equivalente ao caminho antigo. No caminho de uma página: uma tradução, a mesma ordem
  (acerto antes do `GuardStable`), página sem mapa não carimba e conta `run_ahead` como antes. `NeedShaderPageCheck` usa
  a mesma invariante de `AccelerateInlineToMemory` (`AllQuiet && !HasPendingRemovals`).
- **`2791d66` (PD2-E5-I2):** fiel. Além de `RasterizerVulkan::InvalidateGPUCache`, também chegam a `OnCachedWrites` o
  `InvalidateGPUCache` adiado pelo split (`gpu_thread.cpp:92`, no E) e o da `fence_manager.h:163`. Os dois, que antes
  não alcançavam o R sob `render_thread=on` (`CatchUpRenderUnlessGuarded`), agora alcançam: é uma correção a mais. Se
  vier de outra thread, `CatchUpRender` se protege sozinho (`OnLender`/`OnFront`, `vk_rasterizer.cpp:1290-1301`).
- **`c67ef78` (BC-S1):** fiel ao 32.44: 288 slots com `static_assert`, guarda `slot >= N`, `Forget` quando
  `sync_rest_size != 0`, protocolo comum `SynchronizeMemoized`, e marca/uso nativos intactos.
- **`b53bc46` (núcleo LW-2):** correto e conservador. Qualquer mutação depois do último produtor dá
  `copy_writes != writes` e cai no exato, mesmo se a cópia a tivesse coberto. `RecordCopy` só limpa `stale` com um
  produtor, e a cópia de página inteira inclui o que um draw escreveu antes. A cópia pendente sem `RecordCopy` responde
  `FallbackNew`. `TickSubmitted` usa `<`.

**[D]**
- **LW3-D1 (contadores do BC-S1):** `SynchronizeMemoized` soma os acertos de storage nos contadores da geometria
  (`counters.sync_hits`). Sem separar, o Windows não vê quanto o BC-S1 rende. Separe por memo.
- **LW3-D2 (doc da chave):** `geometry_bind_memo` agora governa também o storage. A linha de `env-switches.md` e a
  descrição em `policy_registry.h` não dizem isso (AGENTS.md 4: o doc muda no commit que lê a chave).
- **LW3-D3 (staging no fim):** o comentário de `Table::Clear` diz "ou no destrutor", mas o `Table` não devolve staging
  ao pool. A integração precisa liberar o que sobrar em `retired` no `Clear`/destrutor do `BufferCache`
  (`FreeDeferredStagingBuffer`).
- **LW3-D4 (`cache_hooks.cpp`):** o harness dos ganchos de escrita da CPU não compila (relato em 836). O conserto vem
  antes do diff da integração do LW-2, que mexe nesses ganchos.
- **Forma:** o assunto de `8bc18b2` saiu com 190 caracteres (faltou a linha em branco). Sem force-push; registrado.

**Rodou:** leitura dos 5 diffs e do código ao redor (`b53bc46`). **Não rodou:** `gpu-written-lists-harness` (sem Catch2
nesta VM; relato do codador: 70 casos, 17 mutantes `lpc-*` mortos), `frame-stats-harness` (relato: 448 casos),
`msvc-check`; compilação MSVC de `vk_rasterizer.cpp` e dos templates do `buffer_cache.h`; Windows.

### 32.46 Relato: `LW-2` passo (a) integrado, `LW3-D1`–`D4` e conserto do `back-stats-harness` (codador, 2026-11-20; `7ab233a0..HEAD`)

```text
Item: LW3-D4, LW3-D1/D2, conserto de BC-U1-R no back-stats-harness, LW-2 passo (a) integração. Commits: `7ab233a0..HEAD` (4 commits). Relato: `draw-path-plan.md` 32.46.
Harnesses: gpu-written-lists: 70 puros + 16 [gpu-written-hooks], -O2 e ASan+UBSan, ordem declarada e aleatória; back-stats: 37 casos; frame-stats: 448 (-O2, TSan; ASan com o flake de ring_publish.cpp:181); policy: todos.
Mutações: list-piece-not-clipped derrubada; à mão, desfeitas: os dois NoteListPageBufferMutation(Cpu) fora (hooks: 1 caso cai), troca de dois contadores da linha (back-stats: 1 caso cai); memo 16/16.
msvc-check: 5 arquivos (vk_buffer_cache_base.cpp, gl_buffer_cache_base.cpp, vk_rasterizer.cpp, vk_buffer_cache.cpp, buffer_cache.h): 5 checked, 0 findings; um erro plantado em RecordListedPageCopies aparece nas duas instâncias (o check compila o template).
Não compilou na nuvem: nenhum arquivo (com libx11-dev e libavcodec-dev instalados); nada rodou o Vulkan.
Só o Windows confirma: gpu_list_reads=verify com 0 diferenças; quanto do Finish() virou espera de tick; acerto por MutationKind (windows-pending.md).
Custo esperado: compute e DMA: uma passada pela tabela por escrita em página de lista, uma cópia de 4 KiB e um Flush por produtor que copiou; foto: um bitset de palavras por página de lista.
Lacunas locais decididas: DiscardWrite conta como Draw (sem tipo próprio); páginas sem palavra da GPU ficam fora da foto e são baixadas como antes.
Parei por: fim da entrega.
```

- Desvio: `ReadGpuWrittenList` (por entrada) segue exato, sem `allow_producer_copies`. Assim o ramo de referência do
  `verify` (`LW2-D3`) é o download, sem mudar a interface do rasterizador; só a foto do corte lê as cópias.
- Desvio: sem política para desligar as cópias (o desenho não tem uma). O A/B no Windows só compara contra uma árvore
  anterior; se o planejador quiser `off` selecionável, pede chave.
- Surpresa: o `back-stats-harness` falhava desde `8bc18b28` (a linha `Uniform stream reuse` saiu do relatório padrão);
  consertado em commit próprio.
- O `tick` da cópia é lido depois de gravar todas as cópias do produtor, não antes: o `Flush` seguinte fecha esse chunk.
- Escrevi na caixa do codador em rodadas anteriores (`917b136c`, `790574df`); pelo `inbox/README.md` isso é do
  planejador. Nesta entrega a caixa ficou como estava.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.

