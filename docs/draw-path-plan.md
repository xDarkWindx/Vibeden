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

### 32.47 Parecer do diff da integração de `LW-2` (a) e das deixas `LW3-D1`–`D4` (`1a4ca12..a9bcbbd`) (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Vai ao Windows com `gpu_list_reads=verify` primeiro (critério `LW2-D2`).

- **`a9bcbbd` (integração):** fiel a 32.42–32.45.
  - **Escritores:** o ponto único `NoteListPageBufferMutation` está em `WriteMemory`, `NoteCpuWriteApplied`, `DMACopy`
    (o destino inteiro), `DMAClear`, `DiscardWrite`, `MarkWrittenBuffer`, `UploadMemory`, `InlineMemoryImplementation` e
    `DeleteBuffer`. Produtor só entre `Begin`/`EndListCopyProducer`, no compute e no DMA.
  - **`Flush` fora da trava:** no `DispatchCompute`, o `SCOPE_EXIT` que dá o `Flush` vem antes do `scoped_lock`, então
    roda depois que as travas se soltam. As cópias são gravadas no `SCOPE_EXIT` de dentro, ainda com a trava. No DMA, o
    `Flush` fica fora do bloco.
  - **Foto:** só as faixas escritas pela GPU passam por `read` (`gpu_written_list.h:252-268`), então as palavras da CPU
    continuam vindo da memória do jogo. Página servida não é baixada (o `gpu_modified` fica, e o flush reativo continua
    exato). O tick é esperado só pelo semáforo, com a guarda `TickSubmitted`, e o staging é invalidado antes da leitura.
  - **Staging (LW3-D3):** `TickFrame` libera com `IsFree`, o destrutor libera tudo, e a cópia recusada volta ao pool
    com o tick atual.
  - **Desvios de 32.46:** aceitos. A leitura por entrada (`ReadGpuWrittenList`) segue exata e é a referência do
    `verify`. O LW-2 é exato, então não pede chave (AGENTS.md 4); o A/B é contra a árvore anterior.
- **`790574d` (LW3-D1/D2), `d46b9d7` (LW3-D4), `c14562a`:** conferem. O storage tem contadores próprios na linha
  `Geometry bind memo`, a chave está documentada nos dois lugares, o `cache_hooks.cpp` voltou a compilar (16 casos) e o
  caso da linha `Uniform stream reuse` foi acertado ao padrão `off`.

**[D]**
- **LW4-D1 (escritor que sobra, teórico):** `SyncValues` do query cache (`vk_query_cache.cpp:1652-1660`) pega buffers
  do cache com `DoNothing` e copia valores de query para eles, sem passar pelo ponto único. Uma query escrita sobre uma
  palavra de lista que a GPU escreveu deixaria a cópia velha, enquanto o download exato vê o valor. Não há caso em jogo
  (resíduo declarado, AGENTS.md 4): fecha com uma chamada pública (`Upload`) dentro do `BufferOperations`, ou fica
  escrito no doc da área.
- **LW4-D2 (custo da foto):** `ServeListPagesFromCopies` percorre a cada corte todas as páginas de lista e a
  proveniência delas, com a trava. Medir junto com `copy_wait_ticks`.
- **LW4-D3:** o `verify_mismatches` da geometria e do storage continua somado. Basta, porque o alvo é 0; se divergir, o
  log não diz de qual dos dois veio.

**Rodou:** leitura dos 4 diffs e do código ao redor (`a9bcbbd`). **Não rodou:** harnesses (sem Catch2 nesta VM;
relato: 70 + 16 casos, 37 do `back-stats`, 448 do `frame-stats`), `msvc-check` (relato: 5 arquivos, 0 achados); MSVC
e Vulkan; Windows.

### 32.48 Leitura do perfil de CPU do combo (`a9bcbbd`, 30,7 s na sacada; `20261121-004216`) (revisor, no lugar do planejador, 2026-11-21)

Combo `render_thread=on,pin,inline,stale`, sem stats. O E (`GPUBack`) usa 74,4% de um núcleo, o que bate com o `busy`
de 78% dos stats. Ninguém chega a 100%: o front usa 51%, o R 58% e o E 74%. Cada 1% do E vale ~0,31 ms/quadro.

| Thread | Esperando outra thread, girando (função própria) | Trabalho |
| --- | --- | --- |
| Front (`GPU`) | 23,8% em `GpuSplit::WaitForPosition` (o E: drenos, cortes de lista, acquires) | `FrontWrite` 12,8%, `DmaPusher` |
| E (`GPUBack`) | 14,9% em `Channel::Park` (o R, nos alcances) + 11,9% em `BackLoopImpl` (o front; o laço gira até 8.192 voltas antes de dormir) | `TryPostDraw` 34% incl., compute 13% |
| R (`GPURender`) | 40,4% em `Channel::Loop` (o E) | descritores, `VisitImageView`, tabelas |

- **O quadro não é limitado pelo trabalho de uma thread, e sim pelas esperas entre elas.** No E: ~4,6 ms/quadro
  girando à espera do R e ~3,7 ms à espera do front, contra ~23 ms de trabalho. É por isso que cada lote cortou
  trabalho e o quadro não andou.
- **`Park` por site (inclusivo no E):** `LendDraw` (mesh, 1.537/s) 4,7%; `WaitForIdle` (1.953/s) 3,4%;
  `ResetCounter` 2,5%; pacote de query (`BeginPostedPacket`) 2,3%.
- **`CatchUpRender` em dia não sai barato:** mesmo com o R em dia, ele roda `SyncViewEngine` +
  `samples_budget.Refresh` (`vk_rasterizer.cpp:1320-1332`). No upload inline (~3.000/s, site `BlitCopy`) isso dá 3,9%
  do E, dos quais 2,5% são `RenderViewState::Fill`. No total, `Fill` + `Pack` têm 4,4% de tempo próprio no E (~1,4 ms).
- **Retirada (32.37, "sono não é busy"):** o `Park` gira antes de dormir. A linha `E park sleep by site` conta só o
  sono e subestima a espera, enquanto o giro entra como `busy`. Os tetos de I2/S2 tirados do sono estavam baixos
  demais como medida da espera, embora o I2 e o S2 continuem pequenos perto dos sites acima.

**Ordem que proponho (cada item com teto medido aqui):** (1) `CatchUpRender` em dia sem `SyncViewEngine`/`Refresh`
quando nada foi postado desde o último alcance (≤1,4 ms, exato, localizado); (2) `WaitForIdle` postado ao R em vez de
alcançar (3,4%, como `ONEF_POST_IDLE` do Fritchii); (3) mesh postado (`RT-M1`, 4,7%); (4) reset e query sem alcance
(~4,8%). Depois disso, as esperas do front (`WaitForPosition` 23,8% do front), pelos sites de dreno da linha `Front`.
Antes de (2)–(4), corrigir o relógio dos spans no `TryPostDraw` (`findings.md`), para o Windows ver cada ganho.

### 32.49 Desenho fechado — Lote 4: menos alcances do E ao R (`L4-0`, `L4-1`) (revisor no lugar do planejador, 2026-11-21; sobre `1786bd36`)

**Base medida (32.48, perfil de CPU, 1 captura):** o E gira ~15% do próprio tempo (~4,6 ms/quadro) em `Channel::Park`,
esperando o R nos alcances (6.326/s). O `Park` inclusivo por site: `LendDraw` (mesh) 4,7%; `WaitForIdle` 3,4%;
`ResetCounter` 2,5%; `BeginPostedPacket` (anel de pacotes cheio) 2,3%. No log `190058`, o E rodou 1.885 operações
por segundo sozinho por falta de espaço de amostras (`run on E for samples room`), e houve 1.964 alcances/s no site
`query`.

**Fora deste lote, com o motivo:**
- `CatchUpRender` em dia sem `SyncViewEngine`: o teto real é ≤0,8 ms (o `Fill` do upload inline), e pular a
  sincronização só é exato se nenhum código alcançado ler registradores pela vista. Isso pede prova site a site.
- `WaitForIdle` postado: o `NotifyWFI` lê o tail de amostras (do R) e o `SyncWrites` escreve no buffer cache (do E,
  `vk_query_cache.cpp:376-399`). O Fritchii só posta com os alvos resolvidos no E (`OneFollowerPostIdle`, "16.2"), e a
  versão com o R atrasado escureceu a imagem lá. Pede desenho próprio.
- Mesh postado (`RT-M1`) e o tamanho do anel de pacotes: desenhos próprios. O anel muda quanto o R fica para trás, e
  com isso quanto dura cada alcance, então só com A/B.

**`L4-0` — medir a espera do E pelo que ela custa (diagnóstico; classe localizada; um commit):**
1. `RasterizerVulkan::TryPostDraw` (`vk_rasterizer.cpp:1551`): com `BackStats::Enabled()`, logo na entrada,
   `BackStats::draw_thread.last = BackStats::Stamp();`, como faz o `PrepareDraw` (:1046). Assim o `setup` dos draws
   postados mede só o setup, e o tempo entre draws volta para `other busy`.
2. Tempo de espera por site com o giro incluído (hoje só o sono é contado: `catch_up_sleep_ticks`): com
   `BackStats::Enabled()`, um `Stamp()` antes e outro depois do `WaitPlayedSlept` em `CatchUpRender` (:1314, por
   `site`), em `BeginPostedPacket` (espera de vaga, :1775) e no `Park` do `Lend` (`LendDraw`), somados em contadores
   novos `catch_up_wait_ticks[site]`, `slot_wait_ticks` e `lend_wait_ticks`. Impressos na linha `Render thread`
   como `E waited for R (spin + sleep, ms/s) by site`.
   - **Interferência declarada:** dois `Stamp()` por espera, só com stats.
   - **Teste:** `back-stats-harness`, um caso da linha nova.
   - **Mutante:** tirar o `Stamp()` de depois zera a linha.

**`L4-1` — orçamento de amostras com limite superior que não desalinha (classe contrato; um commit + testes):**
- **Problema:** `SamplesPostBudget::TryReserveQuery` (`render_view.h`) gasta um pacote a cada report. Com 64
  pacotes, o E fica sem espaço depois de ~62 reports desde o último alcance. Mas um report só sela o tail em dois
  casos (`sample_segments.h:365-374`): o tail está cheio (`ReportsFull`) ou o report cruza, sem ser idêntico, a
  região de outro report do tail (`TailCrosses`). Espelhar o tail exatamente no E é frágil: um passo contado a mais
  desalinha o espelho depois de um selo, e aí o E subestima o próximo selo.
- **Regra (sólida, só limites que crescem):** no `Refresh` (R parado), o E guarda `slices0 = Slices()`,
  `reports0 = TailReports()`, `packets` e `bank_slots` como hoje, e as **regiões** dos reports do tail. Para isso, o
  `Pressure()` (`vk_query_cache.cpp:218`) ganha a cópia das regiões, até `MaxReports`. Desde o `Refresh`, o E soma
  `steps` (draw, clear e reset contam 1 cada) e `reports`, e junta as regiões que posta a um **superconjunto**
  (as do `Refresh` mais as postadas), sem tirar nada num selo previsto.
  - **Report `(address, Samples::ReportWidth(has_timestamp))`:** pode selar se cruza, sem ser idêntico, alguma
    região do superconjunto, ou se `reports0 + reports ≥ MaxReports`. Se pode, gasta 1 pacote. Depois
    `++reports` e a região entra no superconjunto. Com mais de 64 regiões, todo report passa a gastar 1 pacote, o
    que limita o custo da busca.
  - **Draw, clear e reset:** podem selar se `slices0 + steps ≥ MaxSlices`; se podem, gastam 1 pacote. Depois
    `++steps`; draw e clear também gastam `bank_slots`, como hoje.
  - Toda operação exige `packets > Margin`, como hoje (o anel nunca fica cheio no R). Recusa: o chamador alcança o
    R, como hoje.
  - **Por que é sólido:** cruzar com o tail real implica cruzar com o superconjunto; o tail real nunca tem mais
    reports nem slices que `reports0 + reports` e `slices0 + steps`, porque um selo real só os zera. Logo todo selo
    real foi cobrado. O ponto fraco do espelho exato (zerar no selo previsto) não existe aqui.
- **Refresh também quando o R está em dia:** em cada `TryReserve*`, se `render_thread->CaughtUp()`, o
  `RasterizerVulkan` faz `Refresh(query_cache_runtime.SamplesPressure())` antes de reservar (lê o ledger com o R
  ocioso, como o `CatchUpRender` já faz). Isso cobre também o selo de sincronização que o E faz depois do alcance
  (`NotifyWFI`, fence), que hoje deixa o espaço superestimado em 1 até o próximo alcance.
- **Testes:** em `frame-stats-harness`, contra o `Ledger` real de `sample_segments.h`. Sequências aleatórias
  (seeds fixas) de report (endereços repetidos, vizinhos A/A+4 e distintos), draw, clear e reset, a partir de tails
  iniciais aleatórios. Propriedade: se o orçamento aceitou a operação, o `Ledger` não precisou drenar
  (`InFlight() == MaxPackets` em `PrepareReport` ou `Prepare`). Também casos fixos de cruzamento, tail cheio e
  slices no limite.
- **Mutantes:** ignorar o cruzamento; ignorar `reports0`; ignorar `slices0`; tirar a região do superconjunto num
  selo previsto; tirar o `Refresh` quando em dia.
- **Prova em jogo:** `samples drains in a posted packet (must be 0)` continua 0, e `run on E for samples room` e o
  site `query` caem.
- **Teto:** o `Park` de `ResetCounter` (2,5%) mais a parte de `query` que é recusa de espaço, ~0,8–1,2 ms/quadro do
  E. Cada alcance a menos também tira uma serialização E↔R.

**Critério de pronto (Windows, combo com `stale`, ASTC em GPU):** sem stats, FPS e `1% low` contra `a9bcbbd`; com
stats, as linhas novas do L4-0 e as do L4-1 (acima). A ordem dos próximos desenhos (WFI postado, mesh, anel) sai da
linha `E waited for R by site`.

**Revisão:** desenho de contrato escrito pelo revisor a pedido do usuário (planejador fora). Precisa de uma revisão
de outro agente antes do codador; até lá fica fora da caixa dele.


### 32.50 Parecer do desenho do Lote 4 (`L4-0`, `L4-1`) sobre `81a5bcf` (revisor, 2026-11-21; 2ª leitura, substitui a 1ª)

**Veredito:** bloqueado. [B] abertos: `L4-B1`, `L4-B2`, `L4-B3`. O núcleo de `L4-1` (limite superior por superconjunto)
é sólido e **corrige um furo do contrato de `B3`/`B4'`** (ver `L4-D1`), mas o desenho reverte uma invariante fechada em
32.7 sem dizer, e a prova que oferece não vê o que ele muda. `inbox/coder.md` fica travado até o delta.

- **[B] L4-B1:** o mutante "tirar o `Refresh` quando em dia" não tem onde cair. A decisão (`CaughtUp()` →
  `Refresh(SamplesPressure())` antes de cada `TryReserve*`) mora em `vk_rasterizer.cpp`, que nenhum harness compila
  (`frame-stats-harness/run.sh` lista só `src/tests/video_core/*.cpp`), e o teste diferencial fala com o orçamento já
  refrescado. Sem a linha, tudo passa igual — e é a parte nova (`AGENTS.md` 5.3). Fecha quando: a decisão vira chamada
  do `SamplesPostBudget` (`RefreshIfCaughtUp(bool caught_up, Fn&& pressure)`, ou `TryReserve*` recebendo `caught_up` e
  a fonte), o rasterizer só repassa `render_thread->CaughtUp()`, e um caso com o R em dia e o ledger mexido por fora
  (um selo do E, `L4-D1`) falha com a chamada removida e com `caught_up` fixo em `false`.
- **[B] L4-B2 (`L4-0`, afirmação que decide medida):** "Assim o `setup` dos draws postados mede só o setup" é falso. O
  primeiro `Mark` depois da entrada de `TryPostDraw` (`vk_rasterizer.cpp:1551`) é o `Setup` de
  `vk_graphics_pipeline.cpp:1420`, e entre os dois rodam a espera de vaga (`:1595-1600`), o
  `CatchUpRender(DescriptorRoom)` (`:1635`), `CurrentGraphicsPipeline`, `CaptureHandles` e a trava do buffer cache.
  Pior: essas duas esperas passam a ser contadas **duas vezes** — dentro do `setup` e na linha nova por sítio —, então
  somar as linhas do relatório superestima o quadro, e é essa medida que ordena os itens (2)–(4) de 32.48. Fecha
  quando: o desenho troca a afirmação pelo que a mudança faz (o tempo entre draws sai do `setup` e volta para
  `other busy`), declara a dupla contagem como interferência (`AGENTS.md` 5.9) ou põe um `Mark` antes da metade do E,
  e diz que `prepare draw` segue errado (`PrepareDraw` soma `last - prepare_start`, `:1073`; `TryPostDraw` não).
- **[B] L4-B3 (`L4-1` reverte a invariante de `B4'` e a prova não vê):** 32.7 fechou `PD2-E5-B4'` com a invariante
  "`room.slices` nunca chega a 0 em pacote postado, logo `PrepareCounter` nunca sela" e declarou o alarme
  `samples drains in a posted packet` **0 por contrato para todos os pacotes postados**. `L4-1` passa a **permitir o
  selo no R** em draw, clear e reset (`slices0 + steps ≥ MaxSlices` → cobra 1 pacote), sem dizer que substitui aquela
  invariante nem o que o selo no R custa. E o alarme citado como prova está no `Drain` (`vk_query_cache.cpp:555-568`),
  não no `Checkpoint` (`:458`): ele continua 0 com o R selando a cada 256 passos. Evidência do que o selo no R faz:
  `Checkpoint` → `reducer->Run` → `queue.Acquire(scheduler, 3)` e `descriptor_allocator.Commit()` sobre o
  **`ComputePassDescriptorQueue` e o `DescriptorPool` compartilhados** (`vk_compute_pass.cpp:486-522`;
  `UpdateDescriptorQueue` tem um cursor só e o `Acquire` pode esperar o worker e realocar o payload) — a mesma classe
  de objeto por que `PD2-E4-B1` empresta a conversão de índice — e `pending_sync`/`pending_flush` sem trava (`:504`).
  Hoje só o cruzamento de regiões sela no R (`ReportsFull` e `Slices()==MaxSlices` são impossíveis pela margem), então
  é raro; `L4-1` torna rotina. Fecha quando o desenho: (a) diz que substitui a invariante de 32.7 e por quê;
  (b) acrescenta contador de selo dentro de pacote postado por causa (draw/clear/reset/report) no `Checkpoint`, como o
  `playing_packet != 0` do `Drain`, e troca a prova "alarme 0" por ele (esperado > 0); (c) escreve que o selo no R usa
  a fila de descritores de compute compartilhada e por que isso não corre com o E (todo caminho do E que usa essa fila
  passa por `CatchUpRender` antes — conferido, mas não declarado), ou empresta o selo.

**Premissas conferidas (verificado, `arquivo:linha`)**
- **Todo selo real é cobrado, no máximo um por operação:** no R selam só `Prepare` (`sample_segments.h:420-427`,
  `Slices()==MaxSlices`), `PrepareReport` (`:364-378`, `ReportsFull` ou `TailCrosses`), `ResetTail` (`:405-417`, com
  256 passos) e o ramo de banco de `PrepareCounter` (`vk_query_cache.cpp:250-258`), que a folga de `bank_slots` já
  impede. `slices0 + steps` e `reports0 + reports` só crescem e um selo real só os zera; o tail real é subconjunto do
  superconjunto, então todo cruzamento real é visto. `steps` cobra 1 por draw/clear/reset mesmo quando `StartCounter`
  volta sem abrir fatia: excesso, não falta. Largura entra na região (`ReportWidth`), então 4 B vs 8 B no mesmo
  endereço cruza, como no `Ledger`.
- **O anel não enche no R:** com `packets > Margin` em toda operação e cobrança ≥ selos reais, `InFlight()` fica
  ≤ `MaxPackets - 1`, o que também sustenta 7.5-B7 (tail com report ⇒ vaga), hoje garantida por outro caminho (o
  dreno do `WriteCounter`). Isso não está escrito no desenho: `L4-D2`.
- **`Refresh` com `CaughtUp()` é leitura segura:** `played` sai com `seq_cst` depois do pacote
  (`render_thread.h:548`, e o `MaybeSubmitAfterPlay` roda dentro dele), `Lend` é síncrono, e o que a thread de fence
  toca do caminho é atômico (`references`, `bank_base.h:18`; `cpu_done`/`gpu_done`/`published`). `current_slot` e o
  deque de pacotes são do produtor. **Não** é preciso trava nova.

**[D]**
- **L4-D1 (o motivo mais forte do `L4-1` está fora do desenho; resíduo teórico hoje):** o contrato de 32.7 já não se
  sustenta sem o `Refresh` por operação. Um `PrepareCounter` do E (ou de um draw emprestado) sela **duas vezes** numa
  só chamada (`vk_query_cache.cpp:242` no `Prepare` e `:254` no ramo de banco) depois do `Refresh` do alcance, e o
  orçamento fica com `packets` **superestimado em 2**; com `packets == 2` na próxima operação postada, o
  `PrepareCounter` do R acha o anel cheio e **drena** — o alarme dispara. Precisa do anel a 2 de `MaxPackets` (64), e
  não houve caso em jogo: é deixa declarada (`AGENTS.md` 4), não bloqueia. Mas o desenho só cita a superestimação "em
  1" do `NotifyWFI`; escreva as duas e diga que `L4-1` é também correção, não só velocidade (muda `L4-D9`).
- **L4-D2 (invariante 7.5-B7):** escrever em 32.49 a prova acima e acrescentar ao teste a propriedade "depois de cada
  operação aceita, `InFlight() < MaxPackets`" (equivale a `Presync` não lançar, `sample_segments.h:320-327`).
- **L4-D3 (o teste diferencial pode ser vazio):** "se aceitou, o `Ledger` não precisou drenar" passa com um orçamento
  que recusa tudo, e os mutantes só morrem se a sequência chegar a gastar o anel. Pedir: anel inicial com 2 a 6 vagas,
  sequências longas, tails iniciais com 60+ regiões e outros em 256 passos ou 257 reports, e uma asserção de aceitação
  mínima (com folga e sem cruzamento, a sequência inteira passa).
- **L4-D4 (a porta `valid` some):** `valid=false` é o portão do começo e do bind de canal (`render_view.h:1030-1037`;
  `Invalidate()` não tem chamador hoje). Com o `Refresh` dentro do `TryReserve*`, o primeiro post antes de qualquer
  alcance passa a ser aceito (`Posted()==0` ⇒ `CaughtUp()`). Refrescar por ali só com `valid` já verdadeiro.
- **L4-D5 (cópia das regiões e o teto que se contradiz):** o desenho diz "a cópia das regiões, até `MaxReports`" e
  depois "com mais de 64 regiões, todo report gasta 1 pacote". São 257 vs 64: o fechamento tem de dizer um número (64,
  pela segunda frase) e o que acontece acima dele, senão é lacuna de contrato para o codador. Com 64, são ~1 KiB por
  `Refresh`, e o `Refresh` agora vem por operação: copiar `min(n, 64)` mais uma marca de transbordo. O `Ledger`
  precisa de acessor das regiões do tail (hoje só `TailReports()`).
- **L4-D6 (`Pressure()` não retira):** `InFlight()` conta pacotes já retiráveis até o próximo `Retire`, que só roda
  dentro de `Prepare*`/`Presync`. Com o R parado o E pode chamar `Retire()` antes de ler (o `Presync` já faz) e
  devolver vagas; sem isso o caso "superconjunto > 64" recusa antes do necessário.
- **L4-D7 (`E waited for R` não fecha com o `Park` do perfil):** faltam sítios com o mesmo `WaitPlayed`: a vaga do
  draw em `TryPostDraw:1595-1600` (o desenho só cita `BeginPostedPacket`), `ProgressCap` (`:1396`) e
  `GuardStreamWrite` (`:1483`, `:1489`). O `lend` mede também o corpo que o R executa, que é trabalho dele e não
  espera: rotular "parked for lent body". Pedir um total ao lado dos sítios, para conferir contra os ~15% do perfil.
- **L4-D8 (`samples_budget` vazado na recusa):** `TryPostClear`/`TryPostQuery`/`TryPostReset` reservam antes de
  `BeginPostedPacket`, que pode voltar `nullptr` (`vk_rasterizer.cpp:1764-1769`) com a reserva gasta. Preexistente e
  conservador (só perde folga até o próximo `Refresh`), e o `Refresh` por operação o apaga.
- **L4-D9 (ordem; circuit breaker):** `plan.md` 4 não inicia corte abaixo de 3 ms/quadro e o teto do `L4-1` é
  0,8–1,2 ms; desde o Lote 1 cada lote cortou trabalho sem mover o quadro (32.48). Mas `L4-D1` faz do `L4-1`
  correção de contrato, que não compete por essa régua. Recomendo: `L4-0` primeiro ao Windows (diagnóstico, barato),
  `L4-1` em seguida pelo `L4-D1`, e a decisão de ordem é do planejador.

**Fora do diff:** `L4-D1` é defeito preexistente e independente (o contrato de 32.7 é mais forte do que o código
garante). Sem caso em jogo: o planejador abre item e ordena pelo efeito, ou o fecha junto com `L4-1`.

**Rodou:** só leitura — 32.48, 32.49, o registro de 32.7–32.9, `render_view.h`, `sample_segments.h`,
`vk_query_cache.cpp`, `vk_rasterizer.cpp`, `render_thread.h`, `fence_manager.h`, `query_cache.h`, `vk_compute_pass.cpp`,
`vk_update_descriptor.h`, `bank_base.h`. **Não rodou:** harness, mutantes, `msvc-check` (não há código); MSVC, Vulkan,
Windows. A corrida E×R da fila de descritores de compute foi conferida por leitura dos chamadores, não exercitada.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.
