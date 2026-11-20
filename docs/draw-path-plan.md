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

### 32.35 Resultado medido do Lote 2 (`2736e86b`, 2026-11-20; `vibeden-logs-20261120-132547.zip`)

Partidas na mesma cena (Ocarina, sacada, 1×, SMAA, ScaleForce, `force_max_clock=false`):
- **`verify` (`20261120-132000`):** `verify_mismatches = 0` em ambos (`BC-U1` e `BC-G1`). O `verify` do `BC-U1` caiu para
  `2,4 FPS` (`stage buffers 93,3%`, `375 µs/draw`) porque `buffer_cache.h:1456` faz `memcmp` em `ref.mapped` (memória
  Write-Combined na PCIe).
- **Base + `gpu_thread_placement=pin` (`20261120-132540` vs `46b9b80d` `20261120-112720`):**
  - `BC-G1` (`geometry_bind_memo=on`) **ganhou**: `bindings kept 50.250/s` (48%), `syncs skipped 114.797/s` (67,6%),
    span `buffers` caiu **`6,2% → 5,3%` (`-0,37 ms/f`)**.
  - `BC-U1` (`uniform_stream_reuse=on`) **regrediu `+1,90 ms/f`**: span `stage buffers` subiu **`7,8% → 12,3%`**
    (`3,24 → 5,14 ms/f`), levando `Back busy` de `32,6 → 33,2 ms` (`11,10 → 11,43 µs/draw`) e o combo sem stats de
    `25 → 24 FPS` (`39,9 → 41,5 ms`). Causa (verificada em `buffer_cache.h:1440-1480`): tabela de `2,46 MiB` estoura o
    L2 de 512 KiB comparando `153 MB/s`, e lê `scratch` antes de checar `Kind::Direct` (`129k/s` cópias duplas).
- **Decisão:** reverter o padrão de `uniform_stream_reuse` para **`off`** no `dev` (`BC-U1-R`); manter `geometry_bind_memo=on`.

### 32.36 Desenho fechado — Lote 3: cortar os ~11 ms/quadro de overhead do `render_thread=on` em `E` (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `PD2-E5-S2`) (planejador, 2026-11-20; sobre `2736e86b`; classe: contrato)

**Diagnóstico medido no próprio Vibeden (`20261120-112520` vs `20261120-112720`):**
- Na Base+`pin`, `E` trabalha `32,6 ms/f`. No Combo+`M1+B5`, `R` assume **`13,7 ms/f`** (e fica `65,4%` ocioso), mas
  `E` só cai para `30,5 ms/f` (`-2,1 ms`) — ou seja, o caminho `render_thread=on` ainda injeta **`~11,6 ms/quadro` de
  overhead próprio em `E`**. Os três maiores culpados medidos no log `20261120-112520` (`[87.820096]`):
  1. **`stream writes: ahead of R 381.066/s` (`15.200/quadro`!)** com `0/s` colisões (`GuardStreamWrite` faz 2
     traduções `GpuToCpuAddress` + `pipeline_cache.AnyEntryOnPages` a cada escrita de CB!).
  2. **`memory invalidate 1.920/s` (`11,4 ms/s` de `park sleep`, 78% do total):** `RasterizerVulkan::InvalidateGPUCache`
     (`vk_rasterizer.cpp:3279`) chama `CatchUpRender` incondicionalmente mesmo quando `cached_writes.empty()` (`gpu.cpp:221`).
  3. **`run on E for samples room 1.769/s` (`query 1.761/s`, `3,0 ms/s` de `park sleep`):** `SamplesPostBudget::TryReserveQuery`
     (`render_view.h:1049`) decrementa `room.packets` a cada report (esgota `MaxPackets=64` a cada 63 reports em vez de
     modelar a selagem de `tail` a cada 256 slices/reports).

Quatro commits independentes, nesta ordem:

1. **`BC-U1-R` — reverter padrão de `uniform_stream_reuse` para `off` no `dev` (`policy_registry.h`, `policy.cpp`, `policy-harness/mutants.py`, `env-switches.md`):**
   - `default_mode = 0` (`off`); `on` e `verify` seguem selecionáveis (nenhum código do `BC-U1` precisa ser apagado agora).
   - Remove imediatamente a regressão medida de `+1,90 ms/f`.

2. **`PD2-E5-G1` — fast-path de 1 página e `QuietPages` em `GuardStreamWrite` (`vk_rasterizer.cpp`, `render_pages.h`):**
   - **Alvo medido:** `381.066/s` chamadas (`15.200/quadro`) em `vk_rasterizer.cpp:1456-1508` com `caught R up 0/s`.
   - **Mecanismo (exato, sem relaxamento):**
     - Quando `(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE` (99,9% das escritas de 4–64 B):
       1. Lê `generation_before = memory.CommandMapGeneration()`, chama `posted.RefreshPools(memory)` e traduz
          `device_address = memory.GpuToCpuAddress(address)` **uma única vez**. Se `!device_address`, retorna.
       2. Testa `posted.marks.AnyPostedUse(*device_address, size)`.
       3. Se não bateu em `AnyPostedUse`: só chama `pipeline_cache.AnyEntryOnPages(...)` se
          `quiet_pages == nullptr || !quiet_pages->AllQuiet(*device_address, size)` (página `AllQuiet` já garante zero
          shader entry nela, mesma invariante de `QuietCommandWrite` `vk_rasterizer.cpp:3064` — verificar também
          `!pipeline_cache.HasPendingRemovals()`).
       4. Confere `RP::GuardStable(generation_before, memory.CommandMapGeneration())`; se estável e sem hit, chama
          `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` direto com o `device_address` já
          traduzido (elimina a 2ª tradução e o lock/lookup de `pipeline_cache` nas `381k/s` chamadas!).
     - Faixas multi-página mantêm o loop existente (também aproveitando `AllQuiet` antes de `AnyEntryOnPages`).
   - **Testes + mutantes (`frame-stats-harness`):** helper puro `NeedShaderPageCheck(all_quiet, has_pending_removals)` +
     mutantes garantindo que `!all_quiet` ou `has_pending_removals` obriga a consulta ao `pipeline_cache`.

3. **`PD2-E5-I2` — `InvalidateGPUCache` sem `CatchUpRender` quando `cached_writes` está vazio (`vk_rasterizer.cpp`, `gpu.cpp`):**
   - **Alvo medido:** `memory invalidate 1.920/s` (`11,4 ms/s` de `park sleep`, 78% do total).
   - **Mecanismo (100% exato):**
     - Remover `CatchUpRender(CatchUpSite::MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache()`
       (`vk_rasterizer.cpp:3279`).
     - Em `GPU::Impl::InvalidateGPUCache()` (`gpu.cpp:221`), quando `cached_writes.empty()`, retorna sem tocar `R`.
     - Quando `cached_writes` não está vazio, `gpu.InvalidateGPUCache()` chama `rasterizer->OnCacheInvalidationBatch(cached_writes)`
       (ou `OnCacheInvalidation` por faixa): garantir que `OnCacheInvalidationBatch` (e `OnCacheInvalidation` se chamado
       fora de `OnCPUWrite`) chama `CatchUpRender(CatchUpSite::MemoryInvalidate)` **uma única vez antes do lote** quando
       `render_thread_on` e `!ranges.empty()` (conferir todos os chamadores de `gpu.InvalidateGPUCache()` em `gpu.cpp`).
   - **Segurança:** `owner checks == 0` e `read ahead == 0` continuam obrigatórios.

4. **`PD2-E5-S2` — `SamplesPostBudget` modelando selagem de `tail` em `R` (`render_view.h`, `vk_query_cache.cpp`):**
   - **Alvo medido:** `run on E for samples room 1.769/s` (`query 1.761/s`, `3,0 ms/s` de `park sleep`).
   - **Mecanismo (exato, sem mexer em `MaxSlices` nem shaders):**
     - Em `SamplesPostBudget` (`render_view.h:1026-1075`):
       - `TryReserveQuery()` **não** consome `room.packets` em todo report; consome apenas `room.reports`. Quando
         `room.reports == 0` (o tail encheu), consome `1` de `room.packets` (se `room.packets > Margin`) e reabastece
         `room.slices = MaxSlices`, `room.reports = MaxReports - 1` (conservador: cada selagem de tail por report ou
         step gasta 1 packet).
       - `TryReserveStep()` (`Draw`/`Clear`, consome `slices` e `bank_slots`) e `TryReserveReset()` (consome `slices`):
         quando `room.slices == 0`, consome `1` de `room.packets` (se `room.packets > Margin`) e reabastece
         `room.slices = MaxSlices - 1`, `room.reports = MaxReports`.
       - Só recusa (`return false`) quando `room.packets <= Margin` ou (em `Draw`/`Clear`) `room.bank_slots <= Margin`.
       - **Guarda conservadora para `Seal` por `Query` cruzando `bank_slots`:** manter `bank_slots` reservado em `Draw`/`Clear`
         (onde `PrepareCounter` abre slice no bank) e `packets > Margin` em todos os 4 métodos; se `R` selar por
         `Checkpoint` em `Query`, nunca abre novo bank slot. Prova em execução: `samples drains in a posted packet (must be 0) == 0`.
   - **Testes + mutantes (`frame-stats-harness`):** testar rollover de `slices` e `reports` consumindo `packets` em
     `SamplesPostBudget` até esgotar `packets` ou `bank_slots`, mais mutantes.

**Critério de pronto (Windows, 1 rebuild):**
1. Base + `pin` (padrão `uniform_stream_reuse=off, geometry_bind_memo=on`): volta a bater ou superar `46b9b80d` (`≤ 32,2 ms` `Back busy`, `≤ 11,0 µs/draw`).
2. Combo (`render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale`) com stats:
   - `samples drains in a posted packet == 0`, `read ahead == 0`, `owner checks == 0`.
   - `memory invalidate` catch-ups cai drasticamente (abaixo de `500/s`), `run on E for samples room` cai de `1.769/s` para `< 200/s`.
   - `E` cai de `30,5 ms/f` e o Combo **passa com folga os 25 FPS** (sem stats).

### 32.37 Parecer do desenho `32.36` (Lote 3) e do `DesenhoArgon.md` (Lotes A, B, C) sobre `698a6b51` (revisor, 2026-11-20)

**Veredito:** `BC-U1-R`, `PD2-E5-G1`, `BC-S1` (A3) e `LW-2` (C3) aprovados para o codador; `PD2-E5-I2` aprovado com
uma condição; o resto volta. [B] abertos: 6. Regra aplicada: cada item cita o teto medido que o põe no caminho crítico.

**Os números do próprio desenho, convertidos para ms/quadro (25 FPS):**
- `memory invalidate` 11,4 ms/s de `park sleep` = **0,46 ms/f**; `samples room` 3,0 ms/s = **0,12 ms/f**. Sono não é
  `busy`: os 30,5 ms do E no combo não descem com I2 nem com S2. Os ~11,6 ms de "overhead" do `render_thread=on` não
  estão nessas esperas; falta a repartição por span do E, combo contra base, para achá-los (pedido abaixo).
- Lote A: `stage buffers` na base é 3,24 ms/f (32.35) + `storage bind` ~1,5 = 4,78. Teto ≤3 ms, não 5,2–6,5: a conta
  soma a regressão do BC-U1, que o `BC-U1-R` já tira. O análogo medido (BC-G1) deu 0,37 ms/f.
- C1: a diferença de *self time* do laço do anel (21,66% contra 12,73% do Fritchii, builds diferentes) dá teto de
  ~2,9 ms/f, não 4,5–6.
- C3 (`Finish` por lista escrita pela GPU): 158–179/s, 67–72 ms/s (Auditor, 4) = **~2,8 ms/f com front, E e GPU
  parados juntos**. É o único item com espera que pára o pipeline inteiro e teto medido.

**[B]**
- **ARGON-B1 (C2, `KC-U1`):** premissa velha. O perfil citado (`dbbc07c`, 11-15) é anterior às páginas quietas
  (`989f7dcf`, 11-16): `AccelerateInlineToMemory` já sai antes de qualquer trava quando as páginas são quietas
  (`vk_rasterizer.cpp:3586-3596`). Não existe `CatchUpSite::InlineToMemory`: o site é `BlitCopy` (:3559), 101/s em
  32.32. O `EXP29=6` do Fritchii não pula o upload: bit 2 é o `TickWork` sem trava (`xfritchx` `gpu.cpp:340`), bit 4
  não guarda a lista de uploads (`kepler_compute.cpp:1491`). Sai do lote; volta só com perfil novo.
- **ARGON-B2 (B1, `TC-M1`):** o modo `fast` padrão pula `PrepareImage` no acerto: o upload de imagem `CpuModified`, o
  `SynchronizeAliases` e o `lru_cache.Touch` (`texture_cache.h:3375-3391`), o que dá imagem errada ou coleta de imagem
  em uso. O `layout_generation` não existe e, se subir a cada `GpuModified`/troca de alvo como o texto pede, sobe a cada
  draw em alvo e zera o acerto. No Fritchii o `EXP32` vem **desligado** (não está em `fritchii_switch_defaults.cpp`
  nem em `BuiltinSwitches`; `switches.md` "Off by default"): os 41 FPS do `ONEF=0` não usam o memo. Desenho aceitável:
  um modo só, exato, como o do `EXP32`: por imagem, sem escrita de CPU a subir nem alias; toque no LRU mantido; `verify`
  contra o caminho completo; teto = `resolve` + `push images` (3,6 ms/f) × acerto, porque os handles continuam sendo
  lidos. Antes, o planejador diz se cabe no `texture_bank_reuse.h` existente (`BankGeneration`).
- **ARGON-B3 (A2, mecanismo 3):** subir `MaxBytes`/`skip size` para 16 KiB muda um padrão de todos os jogos; no
  Fritchii o `EXP116` vem 0 (4096). E 90 × 16 KiB = 1,44 MiB também estoura o L2 que o próprio desenho dá como causa
  da regressão. Só como experimento declarado, com A/B.
- **ARGON-B4 (A2, mecanismo 2):** pular a leitura do guest pela soma de `dirty_gen` exige que todo caminho de escrita
  numa página de UBO (CPU, `cb_data`, upload inline, DMA, escrita da GPU) suba a geração antes do próximo bind. O
  desenho não lista os caminhos. Precisa de um teste por caminho; sem isso, `on` não é padrão.
- **ARGON-B5 (C4 mudança 5, `TM-1`):** fora do caminho crítico. As partidas medidas usam `force_max_clock=false`
  (32.32, 32.35), e a única medida existente vai contra: desligar `force_max_clock` deu 24 contra 27 FPS (`findings.md`,
  `settings-audit.md` 2). Um `sleep` de 2 ms pode baixar o relógio da GPU. Sai do lote, ou entra como chave com A/B.
- **32.36-B1 (`PD2-E5-S2`):** o modelo deixa de contar dois selos que um report causa fora do rollover: o report que
  cruza a região de outro do tail (7.5-B8, `vk_query_cache.cpp:328`, contador `sample_packets_overlap`) e o selo da
  sincronização de um tail com report (`PresyncWrites`). Cobrar um pacote por report é hoje o limite superior que
  garante `samples drains in a posted packet == 0`. Um modelo correto: um pacote por tail com report, mais um por report
  que cruza uma região do tail aberto, mais o rollover. Com teto de 0,12 ms/f, pode ficar para depois.

**Condição (`PD2-E5-I2`):** sob `render_thread_on`, `OnCacheInvalidation` não alcança o R (`CatchUpRenderUnlessGuarded`,
`vk_rasterizer.cpp:1444`), e quem chama é `GPU::Impl` (`gpu.cpp:434`), não um `OnCacheInvalidationBatch` (que não
existe). O alcance sai da entrada e vai para depois de `cached_writes.empty()` e antes do laço de :434, por um método
do rasterizador. O teto (≤0,46 ms/f) depende de quantas das 1.920/s vêm de `InvalidateGPUCache` vazio: o contador
`invalidate_empty` já existe; lê-lo no `112520`.

**[D]**
- **ARGON-D1 (A1):** com `BC-U1-R` o reuso fica `off`; o ganho máximo do conserto é a fração de acerto (7,5–14,8%) do
  custo das cópias rápidas. Deixa. A premissa do `Copy` com `std::array<u8,4096>` embutido é falsa: `Copy::data` é um
  ponteiro para a arena (`uniform_stream_reuse.h:78`), e o `swap` move ~48 bytes. A 2-way de 2,46 MiB e a leitura
  antes do bypass (`buffer_cache.h:1440-1446`) são verdadeiras.
- **ARGON-D2 (C1):** o `known_plain` do compute é uma lista de registradores escrita à mão. Precisa sair da tabela do
  motor (`execution_mask` + métodos tratados no nativo), com um teste que falha se um método com efeito ficar fora.
  Com o teto de ~2,9 ms/f, vem depois de C3 e B1.
- **ARGON-D3 (C3):** é o `LW-2` (`performance-roadmap.md` 5; `gpu-produced-data-plan.md` 15.48 item 2). Use esse
  rótulo e o desenho que já existe, não `LW-C1`.
- **ARGON-D4 (forma):** `DesenhoArgon.md` e `AnáliseArgon.md` estão na raiz, fora dos índices, com links
  `file:///home/antigravity/...` que não abrem aqui. O que for aprovado entra como seção deste doc e as conclusões
  medidas como linhas em `findings.md` (AGENTS.md 10).

**Ordem sugerida ao planejador (pelo teto):** `BC-U1-R` → `LW-2` (~2,8 ms/f, pára tudo) → `PD2-E5-G1` → B1 exato (≤3,6
× acerto) → `BC-S1` (~0,6) → C1 (≤2,9). Soma otimista ~10 ms no E: de 32,6 para ~22–23 ms, ~35–40 FPS sem o R. Os 42–52
do desenho dependem de o R sobrepor de fato, o que nenhuma medida mostrou ainda.

**Pedido ao Windows (sem build novo):** do log `20261120-112520` (combo) e `112720` (base): os spans do E lado a lado,
e as linhas `invalidate empty`, `sample packets overlap/reports full` e `Finish` em `Back thread waits`.

**Rodou:** leitura do `DesenhoArgon.md` inteiro, de 32.36 e do código citado (Vibeden `698a6b51`; Fritchii `dbd3d091`).
**Não rodou:** harness, mutantes, `msvc-check` (só desenho); Windows.

### 32.38 Fechamento do Lote 3 para o codador (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`, `LW-2`) e deltas de `TC-M1` / `RING-P1` (planejador, 2026-11-20; sobre `276947d2`)

**1. Disposição dos `[B]` e `[D]` de `32.37`:**
- **Saem do lote / retirados:** `ARGON-B1` (`KC-U1`, `QuietPages` de `989f7dcf` já cobre `AccelerateInlineToMemory` em `vk_rasterizer.cpp:3586-3596`; `EXP29=6` no Fritchii é `TickWork` sem trava + sem histórico de uploads), `ARGON-B3` (`16 KiB` UBO), `ARGON-B4` (pular leitura guest de UBO stream por `dirty_gen`), `ARGON-B5` (`TM-1` `TurboMode` sleep, fora do caminho crítico com `force_max_clock=false`), `32.36-B1` (`PD2-E5-S2` adiado: teto `0,12 ms/f` e o modelo completo exige `sample_packets_overlap` + `PresyncWrites`).
- **`ARGON-D1` (`BC-U1`):** aceita a correção de leitura (`Copy::data` em `uniform_stream_reuse.h:78` já é ponteiro para a arena, então `std::swap` move 48 B; a regressão de `+1,90 ms/f` veio da 2-way de `2,46 MiB` no L2 de 512 KiB e da leitura de `uniform_reuse_scratch` antes de checar o bypass em `buffer_cache.h:1440-1448`, e a lentidão do `verify` veio do `memcmp` em `ref.mapped` WC). Com `BC-U1-R` virando o padrão para `off`, o conserto opcional (`IsBypassed` antes do read + `verify` comparando `copy->data` em RAM) fica como deixa limpa sem mudar o padrão `off`.
- **`ARGON-D3` (`LW-2`) e `ARGON-D4` (forma):** o item C3 adota o rótulo oficial **`LW-2`** (`gpu-produced-data-plan.md` 15.48 item 2; `performance-roadmap.md` 5), fechado abaixo no item 5; o desenho aprovado mora nesta seção e as conclusões medidas entram em `findings.md`.

**2. Lote 3 — Especificação fechada para o codador (5 itens aprovados em `32.37`, em commits independentes nesta ordem):**

1. **`BC-U1-R` — reverter padrão de `uniform_stream_reuse` para `off` no `dev` (`policy_registry.h`, `policy.cpp`, `policy-harness/mutants.py`, `env-switches.md`, `buffer_cache.h`):**
   - `default_mode = 0` (`off`); `on` e `verify` continuam selecionáveis.
   - Em `BufferCache<P>::BindStreamUniformReused` (`buffer_cache.h:1440-1466`), aproveitar para corrigir os dois defeitos verificados (`ARGON-D1`): (a) se `uniform_reuse->IsBypassed(stage, index)` (método puro `direct_left[Slot(stage, index)] != 0`), contar `direct_skips`, decrementar `direct_left` e retornar `false` **antes** de `GetPointer`/`ReadBlockUnsafe`; (b) no `Mode::Verify` (`:1456`), comparar `verdict.copy->data` (em RAM) com `current` (e se `verdict.copy->ref.mapped == nullptr`, contar mismatch), eliminando a leitura WC via PCIe.
   - Teto medido: recupera imediatamente **`-1,90 ms/f`** (`32.35`).

2. **`LW-2` — cópia na hora do produtor para páginas de command list escritas pela GPU, sem `runtime.Finish()` na frente (`buffer_cache_base.h`, `buffer_cache.h`, `vk_rasterizer.cpp`, `dma_pusher.cpp`, `gpu_written_lists.h`):**
   - **Alvo medido:** `158–179 Finishes/s` (`67–72 ms/s` = **`~2,8 ms/quadro` com Front, `E` e GPU parados juntos** em `TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList`).
   - **Mecanismo (conforme `gpu-produced-data-plan.md` 15.48 item 2 e referência `xFritchx` `buffer_cache.h:698-770,1510-1565` `RecordListedPageCopies` / `ReadListCopy`):**
     - Ao final de um draw ou compute dispatch na thread de trás (`E`) que marcou páginas inscritas em `gpu_written_lists.listed` (`MarkWrittenBuffer` quando `gpu_written_lists.IsListed(page)` é verdadeiro), acumular as páginas de 4 KiB tocadas num `small_vector` por operação (`pending_list_page_copies`).
     - Antes de encerrar o draw/dispatch na trás, `RecordListedPageCopies()`: para cada página `listed` suja, aloca `4096 B` no `StagingBufferPool` (`runtime.DownloadStagingBuffer(4096, true)`), grava `runtime.CopyBuffer(staging.buffer, src_buffer, copies, true)` no `scheduler` atual e publica em `list_page_copies[page]` um registro `{u64 back_seq_or_tick; StagingBufferMap staging; u64 generation;}` protegido por `list_copy_mutex` (ou pelo protocolo de `listed`), atualizando o carimbo da página.
     - Na frente (`TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList` em `vk_rasterizer.cpp:2790-2860`), quando as páginas positivas da entrada já têm cópia publicada pelo último produtor em `list_page_copies`:
       1. Em vez de `DrainBack` + `DownloadMemory` (que dispara `runtime.Finish()`!), a frente espera apenas a trás ter gravado até o produtor (`WaitBack(producer_seq)`) e o `scheduler.Wait(copy_tick)` daquele tick específico (se o tick já completou na GPU, espera zero; se não, espera apenas aquele tick sem `vkQueueWaitIdle` / `Finish()` global!).
       2. Aplica os avisos segurados da CPU (`InvalidateGPUCache` se necessário ou lê a retirada/geração da CPU de `15.44`/`15.69`) e compõe a foto diretamente do `staging.mapped_span` (com `ReadDownload` para invalidar cache não-coerente se aplicável), **sem tocar `buffer_cache.mutex` nem parar `E` ou `R` com `Finish()`**.
     - **Fallback exato e `verify`:** se uma página está sendo vista pela 1ª vez (ainda não era `listed` quando o produtor rodou) ou não tem cópia válida em `list_page_copies`, cai no caminho exato atual (`DrainBack` + `InvalidateGPUCache` + `DownloadMemory`) e inscreve a página em `listed` (a partir do próximo quadro ela terá cópia no produtor). Em `gpu_list_reads=verify`, compara os bytes lidos de `list_page_copies` contra o caminho com dreno e conta qualquer divergência (deve ser `0`).
   - **Testes + mutantes (`gpu-written-lists-harness`):** escrita em página `listed` gerando cópia na hora do produtor, leitura na frente sem `Finish`, 1ª escrita caindo no fallback e inscrevendo, sobrescrita pela CPU (`15.69` `CompleteGuestCpuWrite`) invalidando ou retirando palavras da cópia do produtor, e mutantes cobrindo `copy_tick`, geração da CPU e fallback.

3. **`PD2-E5-G1` — fast-path de 1 página e `QuietPages::AllQuiet` em `GuardStreamWrite` (`vk_rasterizer.cpp`, `render_pages.h`):**
   - **Alvo medido:** `381.066/s` chamadas (`15.200/quadro`) em `RasterizerVulkan::GuardStreamWrite` (`vk_rasterizer.cpp:1456-1508`) com `caught R up 0/s`.
   - **Mecanismo:** conforme `32.36` item 2 (aprovado sem `[B]` em `32.37`): para escrita contida numa única página de 4 KiB (`(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE`), traduz `memory.GpuToCpuAddress(address)` **uma única vez**, testa `posted.marks.AnyPostedUse(*device_address, size)` e só chama `pipeline_cache.AnyEntryOnPages` quando `!NeedShaderPageCheck(quiet_pages != nullptr && quiet_pages->AllQuiet(*device_address, size), pipeline_cache.HasPendingRemovals())` é falso; se `RP::GuardStable(generation_before, memory.CommandMapGeneration())` e `!hit`, chama `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` reutilizando `*device_address`. Faixas multi-página também usam `NeedShaderPageCheck` antes de `AnyEntryOnPages`.
   - **Testes + mutantes (`frame-stats-harness`):** `NeedShaderPageCheck(all_quiet, has_pending_removals)` + mutantes.

4. **`PD2-E5-I2` — `InvalidateGPUCache` sem `CatchUpRender` quando `cached_writes` está vazio (`vk_rasterizer.cpp`, `vk_rasterizer.h`, `rasterizer_interface.h`, `gpu.cpp`):**
   - **Alvo medido:** `memory invalidate 1.920/s` (`11,4 ms/s` de `park sleep`, teto `≤ 0,46 ms/f`).
   - **Mecanismo com a condição de `32.37` incorporada:**
     - Remover `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache()` (`vk_rasterizer.cpp:3279`).
     - Em `RasterizerVulkan::OnCachedWrites` (`vk_rasterizer.cpp:3111-3112`) — que é o método que `GPU::Impl::InvalidateGPUCache()` (`src/video_core/gpu.cpp:259,264`) chama após `if (cached_writes.empty()) return;` (`:221`) — e em `RasterizerVulkan::OnCachedWrite` (`:3239`) / `OnCacheInvalidation` (`:3215`), trocar `CatchUpRenderUnlessGuarded()` por `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` quando `!writes.empty()` (ou adicionar `rasterizer->CatchUpRenderForCacheInvalidation()` chamado em `GPU::Impl::InvalidateGPUCache()` logo antes de `OnCachedWrites(cached_writes)` em `gpu.cpp:255`). Conferir também `gpu.cpp:434` (`InvalidateRegion` com `preserve_gpu_writes`): como `FlushRegion` na linha `:433` já faz `CatchUpRender(MemoryFlush)`, e `OnCacheInvalidation` na linha `:434` (ou `OnCachedWrites`) passa a fazer `CatchUpRender(MemoryInvalidate)` quando há escritas a aplicar, `R` é sempre alcançado antes de tocar `texture_cache`/`pipeline_cache`, e **nunca** quando `cached_writes.empty()`.

5. **`BC-S1` — `SyncMemo` estendido a `SynchronizeAndMarkStorageBinding` (`geometry_binding_memo.h`, `buffer_cache_base.h`, `buffer_cache.h`):**
   - **Alvo medido:** span `storage bind` `~1,5 ms/f` (`SynchronizeAndMarkStorageBinding` `0,63 ms/f` no perfil CPU).
   - **Mecanismo (aprovado em `32.37`):**
     - Em `VideoCommon::GeometryBindingMemo` (`geometry_binding_memo.h`), parametrizar `SyncMemo<std::size_t N = NumSlots>` (mantendo `NumSlots = 33` para geometria e adicionando `inline constexpr std::size_t NumStorageSlots = 6 * 16;` = 96 slots para cobrir os 5 estágios gráficos + 1 estágio compute × 16 storage buffers).
     - Em `BufferCache<P>`, adicionar `GeometryBindingMemo::SyncMemo<GeometryBindingMemo::NumStorageSlots> storage_sync_memo;`, limpo nos mesmos sítios de `geometry_sync_memo` (`BindChannel`, `Clear`).
     - Passar o índice linear `storage_slot = stage * 16 + index` (para gráficos `stage in 0..4`, para compute `stage = 5`) para `SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer, const Binding& binding, bool is_written, bool needs_sync)`.
     - Dentro de `SynchronizeAndMarkStorageBinding`: `PlanNativeStorageUse` (`buffer_cache.h:2784`), `buffer.MarkUsage`, `MarkWrittenBuffer` e `NoteGpuReach` **continuam rodando sempre**; apenas a chamada `SynchronizeBuffer(buffer, binding.device_addr, use.sync_now)` (quando `use.sync_rest_size == 0`, `geometry_memo_mode != Mode::Off` e `!Settings::IsGPULevelHigh()`) passa pelo `storage_sync_memo` com a mesma lógica e verificação `Mode::Verify` de `SynchronizeGeometry` (`buffer_cache.h:2215-2251`). Quando `use.sync_rest_size != 0` (1ª vez no quadro que sincroniza além da janela), roda ambos os `SynchronizeBuffer` e atualiza/esquece o slot.
   - **Testes + mutantes (`frame-stats-harness`):** `SyncMemo<NumStorageSlots>` + mutantes.

**3. Resposta a `ARGON-B2` (`TC-M1` exato) e `ARGON-D2` (`RING-P1`) — desenho para a fila logo após o Lote 3:**
- **Sobre `ARGON-B2` (cabe em `texture_bank_reuse.h`?):** verificado em `src/video_core/texture_cache/texture_bank_reuse.h` e `texture_cache.h:3446-3591`:
  - `TextureBankCache` (`TryReuseViewBank` / `TryReuseSamplerBank`) só é chamado pelo caminho de **tabelas compactas** (`VisitBankImageViews` para shaders com `compact_texture_table`, ex. bancos de 1.250 texturas do FE). Já no Ocarina, boa parte dos draws passa pelo caminho **escalar** `VisitImageView(u32 index, bool compute)` (`texture_cache.h:811`) e `GetSamplerId(u32 index)` (`vk_pipeline_cache.cpp`), que hoje fazem lookup em `std::unordered_map` (`channel_state->image_view_ids` e `sampler_ids`) e chamam `PrepareImageView` a cada bind.
  - Porém, `texture_bank_reuse.h` **já tem a infraestrutura de validade exata** que `ARGON-B2` pediu: `TextureCache::bank_generation` já sobe em toda criação/deleção/reescala de imagem ou view e em todo `TextureCache::WriteMemory` quando uma imagem ganha `CpuModified` (`texture_cache.h:913`), e `StoreViewBank` (`:3528-3539`) já separa imagens limpas (`!CpuModified && aliased_images.empty()`) das imagens com alias!
  - Portanto, o desenho exato de `TC-M1` (modo único `texture_View_memo=off|on|verify`) **reaproveita `bank_generation` e as regras de `texture_bank_reuse.h`** dentro de `VisitImageView` / `GetSamplerId`: um vetor direto indexado por `index` no `channel_state` (`flat_image_views[index]` / `flat_samplers[index]`, sem `unordered_map` quando `index <= current_limit`), guardando `{ImageViewId view_id; ImageId image_id; u64 generation; u64 frame_tick; bool clean_no_alias;}`:
    - Quando `!is_new` em `table.Read(*gpu_memory, index)` e `entry.generation == bank_generation`: recupera `view_id` em $O(1)$ sem `unordered_map::find`; se `entry.clean_no_alias`, atualiza apenas `lru_cache.Touch(slot_images[image_id].lru_index, frame_tick)` quando `entry.frame_tick != frame_tick` (exatamente como `TryReuseViewBank` faz em `texture_cache.h:3471-3476`!) e pula `RefreshContents`/`SynchronizeAliases`; se `!clean_no_alias`, chama `PrepareImage(image_id, false, false)`. Em `verify`, roda `unordered_map::find` + `PrepareImageView` e confere que o `ImageViewId` retornado é idêntico e que nenhuma imagem `clean_no_alias` tinha `CpuModified` ou alias pendente.
- **Sobre `ARGON-D2` (`RING-P1`):** aceito integralmente. Quando `RING-P1` entrar (após o Lote 3 e `TC-M1`), o bitmap `known_plain` de 3D e de Compute será derivado por função `constexpr`/inicialização a partir de `execution_mask` do motor mais a lista de métodos interceptados pelo `NativeMacroEngine`, com teste unitário no `command-list-harness` varrendo todos os métodos `0..0xE00` e falhando se qualquer método com handler em `execution_mask` ou no motor nativo estiver marcado como `plain`.

### 32.39 Parecer do fechamento `32.38` sobre `2b32b920` (revisor, 2026-11-20)

**Veredito:** `PD2-E5-G1` e `BC-S1` seguem como estão. `BC-U1-R` segue **só como reversão do padrão**. `PD2-E5-I2` segue
com o local trocado (I2-B1). **`LW-2` não segue:** o 32.37 aprovou o item e o teto; o mecanismo apareceu só no 32.38 e
é de contrato. [B] abertos: 3. O pedido em `docs/inbox/coder.md` já foi despachado; o planejador o corrige antes que o
codador chegue aos itens 1, 2 e 4.

**[B]**
- **BC-U1-R-B1:** o `verify` proposto compara `verdict.copy->data` com `current`. É a mesma comparação que deu o acerto
  em `Table::Find` (`uniform_stream_reuse.h:111-116`), então nunca diverge. O risco que o `verify` existe para pegar está
  na cópia que a GPU lê (`ref`/tick do stream), e esse fica sem prova. Além disso, o `ARGON-D1` era deixa, não pedido, e
  misturar código na reversão quebra "um efeito por commit". O commit 1 é só o padrão `off`. O bypass antes da leitura,
  se entrar, vai em commit próprio. Um `verify` com sentido confere a validade do `ref` (tick e epoch) e lê a memória
  mapeada em amostra (1 em N), declarando a interferência.
- **I2-B1:** trocar o `CatchUpRenderUnlessGuarded` de `OnCacheInvalidation`/`OnCachedWrite` faz threads de fora do E
  chamarem `CatchUpRender`. `ThreadManager::InvalidateRegion` e `FlushAndInvalidateRegion` (`gpu_thread.cpp:162`,
  `:176`) chamam `OnCacheInvalidation` da thread de quem chama, que é a CPU do jogo. Em `gpu.cpp:434` o
  `FlushRegion` da linha 433 já alcança o R. O alcance novo vai **só** em `OnCachedWrites` (`vk_rasterizer.cpp:3111`),
  quando `!writes.empty()`: é o único caminho de `GPU::Impl::InvalidateGPUCache` (`gpu.cpp:259`, `:264`), que roda no
  E. O desenho escolhe isso; não deixa a alternativa para o codador.
- **LW-2-B1:** o mecanismo do 32.38 não fecha o contrato que o 15.48 item 2 pede ("protocolos de CL-B3 e CL-B4:
  posição do escritor, canal pendente, staging não coerente; desenho próprio"). Quatro lacunas verificadas:
  1. **Quem grava a cópia.** "Ao fim de um draw ou dispatch no E": com `render_thread=on` o draw postado é gravado pelo
     R. Uma cópia gravada pelo E sai antes do draw que escreve a página e copia o dado velho. O dispatch alcança o R e
     roda no E (`CatchUpSite::DispatchCompute`, `render_view.h:873`), então só ele dá ordem certa. Ou o produtor draw é
     emprestado ao E, ou cai no caminho exato.
  2. **A frente não pode chamar `scheduler.Wait`.** O `Wait` tem o protocolo de teto do PD2-E4-B3
     (`vk_scheduler.h:289-303`: move o teto conforme a thread que chama, é E ou R) e dá `Flush` se o tick ainda é o
     aberto. Da frente isso é corrida com o E gravando. Precisa de: o E submete o tick da cópia, e a frente espera só um
     tick já submetido, pelo semáforo, sem `Flush`.
  3. **A frente não toca os caches sem dreno.** "Aplica os avisos segurados (`InvalidateGPUCache` se necessário)" sem
     `Drain` fere a regra que deixa a frente usar o rasterizador só depois do dreno (`dma_pusher.cpp:508`). As escritas
     seguradas da CPU (15.44/15.69) precisam de um caminho que não toque o cache, ou a entrada cai no exato.
  4. **Vida do staging e posição do produtor.** `DownloadStagingBuffer(4096, true)` é adiado: quem libera, e quando? O
     `WaitBack(producer_seq)` não existe; qual contador do E diz "gravou até o produtor"? E uma página que atravessa dois
     buffers gera duas cópias.
  Teto e ordem continuam valendo (~2,8 ms/f). Volta como desenho próprio em rodada única, com a referência
  (`xfritchx` `RecordListedPageCopies`/`ReadListCopy`) lida nesses quatro pontos.

**[D]**
- **BC-S1-D1:** "atualiza/esquece o slot" quando `sync_rest_size != 0`: esquecer (`Forget`) é o seguro; o desenho diz
  qual.
- **TC-M1 (esboço da seção 3):** a base confere, porque `bank_generation` sobe na marca `CpuModified`
  (`texture_cache.h:913`), na criação (`:2935`) e na remoção de views (`:1931`, `:3260`). Reviso quando fechar.

**Rodou:** leitura do 32.38, do pedido ao codador e do código citado (`2b32b920`). **Não rodou:** nada além disso.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.

