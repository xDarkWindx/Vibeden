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
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional (26.2); PD-2 E1–E3 `aprovado`; E4 `aprovado` (B8 fechado, 29.21); **E4e (`handle_tables`) `bloqueado` (PD2-E4e-B1, 31.2); E5 `aprovado` (B1 32.5; B3/B4' 32.9); AUD-B1/AUD-D1..D7 e Lote 4 (`L4-0`/`L4-1`) `aprovado` (32.58; L4 validado em `824fb44`, falta `Accurate` no Windows)** | 24, 29, 31, 32 |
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

### 32.52 Auditoria de rotina do código de 2026-11-20 (`8174258..a9bcbbd`) (revisor, 2026-11-21)

Releitura, a pedido do usuário, dos 11 commits de código de ontem — Lote 2 (`691d52f` BC-U1, `2beb9d2` BC-G1,
`2736e86`), Lote 3 (`8bc18b2` BC-U1-R, `e066978` G1, `2791d66` I2, `c67ef78` BC-S1), `LW-2` (`b53bc46` núcleo,
`a9bcbbd` integração, `790574d`) e as ferramentas (`d46b9d7`, `c14562a`) —, incluindo o que 32.34, 32.45 e 32.47
(registro) já aprovaram. Substitui aqueles três pareceres como veredito corrente do código de ontem. O rótulo 32.51
fica reservado ao relato do Lote 4 que `inbox/coder.md` pede. O merge `1c2cb94` é a borda do clone raso, não código.

**Veredito:** 1 [B] novo (`AUD-B1`, em código já no `dev` com padrão `on`), 7 [D]. Nada do que foi aprovado antes se
mostrou errado; o [B] é um efeito colateral que o `verify` do próprio item não consegue ver.

- **[B] AUD-B1 (BC-G1, `geometry_bind_memo=on`, padrão): o memo de binding engole a espera de fences `Accurate`.**
  `FindBuffer` não é função pura: com `Settings::IsGPUFenceBehaviorAccurate()` ela faz
  `SynchronizeBufferWrites(buffer)` → `runtime.Wait(buffer.getWriteTick())`
  (`buffer_cache.h:3105-3140`, `FindBuffer`/`SynchronizeBufferWrites`). Num acerto do memo, `GeometryBinding`
  (`buffer_cache.h:2180-2190`) devolve o binding guardado e **não chama `compute()`**, logo não chama `FindBuffer`:
  a espera que o modo `Accurate` promete deixa de acontecer em todo draw cujo vertex ou index binding é reaproveitado,
  sem contador e sem linha de log. O `verify` não vê: ele compara `device_addr`, `size` e `buffer_id`
  (`buffer_cache.h:2193-2206`), que são idênticos — a diferença é o efeito colateral, não o resultado. O memo de sync
  se protege com `Settings::IsGPULevelHigh()` (`SynchronizeMemoized`), mas o de binding não tem guarda nenhuma, e
  `IsGPUFenceBehaviorAccurate` é outra configuração: com acurácia normal e fences `Accurate` o memo está ligado.
  Fecha quando uma destas estiver no código e dita no doc: (a) o memo de binding também desliga sob
  `IsGPUFenceBehaviorAccurate()`; (b) o acerto chama `SynchronizeBufferWrites(slot_buffers[kept->buffer_id])` antes de
  devolver; ou (c) 32.30 item 2 declara que a espera cai, por que isso é seguro, e um contador a mostra. Grau:
  verificado no código; sem caso em jogo medido (o usuário roda fences `Default`/`Balanced` nos logs que vi).

**[D]**
- **AUD-D1 (`LW-2`, premissa que sustenta tudo e não está escrita):** a cópia de uma página só é válida porque o
  comando de cópia entra no scheduler **depois** da escrita do produtor. Isso vale hoje só porque produtor é apenas
  `DispatchCompute` e `AccelerateDMA::BufferCopy` (`vk_rasterizer.cpp:2613-2637`, `:3828-3846`), e nenhum dos dois roda
  dentro da metade do E de um draw postado — onde os comandos de buffer vão para o pacote
  (`command_stager`, `DrawCommandsScope` só existe em `vk_graphics_pipeline.cpp:1604`, `:2753`) e o R os toca depois.
  Se um dia o compute ou o mesh forem postados (é o item (3) da ordem de 32.48), a cópia passa a ser gravada antes da
  escrita e o front serve **bytes antigos de command list** sem nenhum alarme. Peço: a frase no doc e uma guarda barata
  em `RecordListedPageCopies` (pular e contar se `command_stager.Open()` ou `RenderPages::playing_packet != 0`).
- **AUD-D2 (`LW-2`, ponteiro que sobrevive à aposentadoria):** `list_copy_served` guarda `staging->mapped_span.data()`
  (`buffer_cache.h`, `ServeListPagesFromCopies`) e é usado por `ReadListBytes` durante `snapshot.Build`. Um
  `DeleteBuffer` no meio (um `DownloadMemory` da mesma volta pode causá-lo) chama `NoteMutation(Delete)` → `Retire`,
  que só move o staging para a lista de aposentados; quem libera é `FreeListPageCopies`, no `TickFrame`. Funciona, mas
  só por isso: se a aposentadoria passar a liberar, o front lê memória devolvida ao pool. Declarar no header do
  `Table`, ou copiar os bytes servidos.
- **AUD-D3 (`LW-2`):** `complete` é sempre `true` no único chamador (`RecordListedPageCopies`), e `covered` já expressa
  a incompletude (as palavras fora de um buffer não entram). O campo e o teste `!entry.complete` são mortos em
  produção: ou cai, ou passa a ser `false` quando uma peça da página não tem buffer.
- **AUD-D4 (BC-U1, BC-G1, BC-S1, `LW-2`):** `Clear()` não tem chamador em nenhuma das quatro tabelas
  (`UpdateMemo`, as duas `SyncMemo`, `UniformStreamReuse::Table`); só `ListPageCopies::Table::Clear` é chamado
  (`FreeListPageCopies(true)`). Está correto — as chaves se autovalidam (`binding_epoch`, `dirty_sum`,
  `map_generation`, o tick e os bytes) —, mas três comentários prometem um ciclo de vida que não existe ("a channel
  bind, a device loss") e o próximo leitor vai contar com ele. Apagar o método ou o comentário.
- **AUD-D5 (BC-U1, `verify`):** o modo lê `copy->ref.mapped`, que é memória mapeada da GPU; o próprio código diz, 60
  linhas abaixo, que ler isso de volta "cost hundreds of microseconds per draw"
  (`buffer_cache.h`, `BindHostGraphicsUniformBuffer`). A linha de log do modo não declara essa interferência
  (`AGENTS.md` 5.9); `findings.md` já registra "`verify` lia WC". Uma frase no log fecha.
- **AUD-D6 (verificação, dois casos no mesmo dia):** `8bc18b2` (BC-U1-R) mudou um **padrão** sem rodar o
  `back-stats-harness`, que afirma a tabela do relatório, e deixou um caso falhando no `dev` até `c14562a`; `2beb9d2`
  (BC-G1) entrou com um membro `binding_epoch` duplicado, que só o MSVC pega, consertado em `2736e86`. Os dois dizem
  a mesma coisa: mudança de padrão pede o harness do relatório, e mudança em header que a nuvem não compila pede o
  build do Windows antes do item seguinte. Com o `--commits` isso não aparece; é regra de entrega (`AGENTS.md` 6).
- **AUD-D7 (BC-S1):** `SyncMemo::Store`/`Forget` ignoram em silêncio um `slot` fora da faixa (`AGENTS.md` 5.1). Os
  `static_assert` de `buffer_cache_base.h:90-93` já tornam isso impossível: vira `ASSERT` ou sai.

**Conferido e correto (verificado no código, grau por item)**
- **BC-U1:** o acerto é exato — `tick == epoch` com `epoch = scheduler.CurrentTick()` garante que a região de staging
  não foi reciclada (o pool só reusa região de tick concluído, e o tick corrente não concluiu); os bytes são
  comparados, e o que foi comparado é o que vai ao stream (a cópia vai do próprio `entry->data`). Um submit entre a
  leitura do epoch e o bind só gera falso negativo. O `swap` com a via hasheada troca também o ponteiro da arena, que é
  o do slot, não `arena + i*MaxBytes`: continua válido. Os níveis `Full` de estatística desviam da tabela, então os
  caminhos de V10.3 ficam como eram.
- **BC-G1 (memo de sync):** sólido. A soma de gerações só cresce (`next_dirty_generation`, `word_manager.h:27-31`),
  então soma igual ⇒ nenhuma geração subiu; e `RaiseDirtyGeneration` está nos três sítios que ligam `cpu_hint`, que são
  os únicos que acendem bit CPU ou Untracked (`ChangeRegionState` com `enable` e `CPU`/`CachedCPU`, e
  `FlushCachedWrites`), mais o manager reaproveitado (`memory_tracker_base.h`, `CreateManager`). Sem bit CPU,
  `SynchronizeBuffer` devolve `true` sem fazer nada, logo pular é idêntico a chamar; `gpu_modified_ranges` só subtrai
  do upload, então não pode tornar sujo o que estava limpo. Guardar a soma **de depois** do sync cobre bit aceso
  durante ele.
- **BC-G1 (memo de binding), fora do `AUD-B1`:** a chave tem todas as entradas do resultado; o `binding_epoch` sobe nos
  três sítios que mexem no `page_table` (`CreateBuffer`, `ChangeRegister`, `DeleteBuffer`), e a limpeza de entrada velha
  dentro de `ResolveOverlaps` acontece sob o `++binding_epoch` do `CreateBuffer` que a chama. Geração ímpar (remap em
  curso) nunca é guardada, logo nunca casa.
- **BC-S1:** o layout de slots está amarrado por `static_assert` a `NUM_STAGES`, `NUM_STORAGE_BUFFERS` e
  `NUM_COMPUTE_STORAGE_BUFFERS`; a janela e o resto (dois syncs) esquecem o slot.
- **PD2-E5-G1:** o caminho de uma página é equivalente ao laço (página não mapeada pulada, mesmo `hit`, mesmo stamp), e
  a premissa do bit quieto é a mesma que `InnerInvalidation` e `QuietCommandWrite` já usam em produção (20.1).
- **PD2-E5-I2:** `GPU::Impl::InvalidateGPUCache` só alcança o rasterizer por `OnCachedWrites` (`gpu.cpp:259`, `:264`) e
  nunca com a lista vazia; o que roda antes do alcance (`GatherGPUDirtyMemory`, o diagnóstico) não toca nada do R. O
  `CatchUpRenderUnlessGuarded` antigo era no-op com `render_thread=on`, então o alcance novo é mais estrito, não menos.
- **`LW-2`:** `snapshot.Build` só pede `read` das faixas de proveniência (`gpu_written_list.h:252-268`), e
  `gpu_words ⊆ covered` cobre exatamente essas; `covered` só tem palavra inteira dentro de uma peça de buffer. Mutação
  depois do produtor aparece como `copy_writes != writes` (inclusive quando o `RecordCopy` vem depois dela). O tick
  só é esperado quando já foi submetido (`TickSubmitted`), e a recusa cai no download com linha de erro.
  `ForEachListRun` é ordenado por contrato nas duas pontas, então o `lower_bound` de `list_copy_served` é válido; um
  desordenamento daria falso negativo (download a mais), não byte errado. O `EndListCopyProducer` duplicado em
  `AccelerateDMA::BufferCopy` é inócuo (`list_copy_producer` é `bool`).
- **Ferramentas:** o stub de `CacheLockMark` em `cache_hooks.cpp` é inerte, então o harness não pega o alarme de
  PD2-E4-B2 — declarado na linha do `validation-log`. A tabela do `back-stats-harness` deixou de afirmar a linha do
  BC-U1 em vez de parametrizá-la: um mutante que nunca imprima a linha sobrevive àquele harness (o `Format` tem teste
  próprio).

**Rodou:** só leitura dos 11 diffs e do código ao redor (`buffer_cache.h`, `buffer_cache_base.h`, `word_manager.h`,
`memory_tracker_base.h`, `uniform_stream_reuse.h`, `geometry_binding_memo.h`, `list_page_copies.h`,
`gpu_written_registry.h`, `gpu_written_list.h`, `vk_buffer_cache.cpp/h`, `vk_compute_pass.cpp`, `vk_rasterizer.cpp`,
`gpu.cpp`, `fence_manager.h`, `query_cache.h`). **Não rodou:** harnesses e mutantes (sem Catch2 nesta VM), `msvc-check`
(nenhum arquivo mudou), MSVC, Vulkan, Windows. Nada foi medido: os graus acima são de leitura.

### 32.53 Delta do Lote 4 sobre 32.50 e decisão da auditoria 32.52 (revisor no lugar do planejador, 2026-11-21; sobre `38ffe97e`)

Conferi no código os 3 [B] de 32.50 e o [B] de 32.52: os quatro procedem (`vk_rasterizer.cpp:1595-1635`,
`vk_compute_pass.cpp:486-509`, `vk_query_cache.cpp:557-564`, `buffer_cache.h:2187-2192` e `:3105-3110`). As [D] são
aceitas como escritas, salvo onde está dito.

**`L4-1` refeito (fecha L4-B1, L4-B3, L4-D1..D6, D8):**
- **Mantém a invariante de 32.7** (L4-B3): `slices`, `reports` e `bank_slots` continuam sendo gastos e recusados como
  hoje. Draw, clear e reset nunca selam no R, e o tail nunca enche no R. A única mudança é **quando um report gasta
  pacote**: só se pode cruzar, sem ser idêntico, alguma região do superconjunto (regiões do tail no `Refresh` mais as
  postadas desde então). Esse selo por cruzamento é o único que já acontece no R hoje, então a fila de descritores
  de compute do `Checkpoint` não ganha caso novo. Os passos e o "tail cheio" do 32.49 saem.
- **Prova em jogo** (troca a do alarme): contador novo `samples seals in a posted packet` por causa (`cross`, `full`,
  `slices`, `reset`), no `Checkpoint` com `RenderPages::playing_packet != 0`, como o `Drain` faz. Esperado: só `cross`
  pode ser maior que 0; os outros três são 0 por contrato.
- **`Refresh` dentro do orçamento** (L4-B1, L4-D4): `SamplesPostBudget::RefreshIfCaughtUp(bool caught_up, Pressure&&
  pressure)` refresca só se `valid` e `caught_up`. Todo `TryReserve*` recebe `caught_up` e a fonte. O rasterizador só
  repassa `render_thread->CaughtUp()` e `[&]{ return query_cache_runtime.SamplesPressure(); }`. Caso de teste: R em
  dia, ledger com selo feito por fora (o duplo selo do `PrepareCounter` de L4-D1). Ele falha sem a chamada e com
  `caught_up` fixo em `false`.
- **L4-D1 aceito como motivo:** o `L4-1` também fecha o defeito preexistente. Depois do `Refresh`, um `PrepareCounter`
  do E sela até duas vezes, e o orçamento fica superestimado em 2. O refresh com o R em dia corrige isso.
- **Regiões (L4-D5, L4-D6):** o `Ledger` ganha `ForEachTailRegion`. O `Pressure()` copia `min(n, 64)` regiões e marca
  `regions_overflow` se n > 64; com transbordo, todo report gasta 1 pacote (como hoje). Antes de ler, o `Pressure()`
  chama `ledger.Retire()` (R parado).
- **Testes (L4-D2, L4-D3):** o diferencial contra o `Ledger` real ganha:
  - anel inicial com 2 a 6 vagas, sequências longas e tails com 60+ regiões;
  - a propriedade "depois de cada operação aceita, `InFlight() < MaxPackets`";
  - uma asserção de aceitação mínima: com folga e sem cruzamento, a sequência inteira passa;
  - os mutantes de 32.49 que sobram, mais "cruzamento ignorado no superconjunto do `Refresh`".
- **L4-D8:** fica como está (preexistente, conservador; o `Refresh` por operação o apaga).

**`L4-0` refeito (fecha L4-B2, L4-D7):**
- `TryPostDraw` zera `draw_thread.last` na entrada e marca um balde novo **`post entry`** logo antes do `Configure`.
  Com isso o `setup` mede só o setup do `ConfigureSplitImpl`, e o `post entry` leva a espera de vaga, o
  `CatchUpRender(DescriptorRoom)`, o `CurrentGraphicsPipeline`, o `CaptureHandles` e a trava.
- **Interferência declarada:** as esperas aparecem também na linha por site (contagem dupla entre `post entry` e
  `E waited for R`), e `prepare draw` continua sem os draws postados (`:1073`).
- **Sites (L4-D7):** além de `CatchUpRender`, `BeginPostedPacket` e `LendDraw`, entram a vaga em `TryPostDraw`
  (`:1595`), `ProgressCap` (`:1396`) e `GuardStreamWrite` (`:1483`, `:1489`), com um **total** ao lado. O `lend`
  passa a se chamar `parked for lent body` (inclui o corpo que o R executa).

**Ordem (L4-D9):** `L4-0` primeiro (diagnóstico) e `L4-1` em seguida, pelo L4-D1.

**Auditoria 32.52:**
- **AUD-B1: opção (b).** No acerto de `GeometryBinding`, com `Settings::IsGPUFenceBehaviorAccurate()` e
  `kept->buffer_id` não nulo, chamar `SynchronizeBufferWrites(slot_buffers[kept->buffer_id])` antes de devolver. O
  id vale porque o `binding_epoch` da chave não mudou. É exato e mantém o ganho no modo padrão.
  - **Teste:** `frame-stats-harness`, caso do acerto com o modo `Accurate` que conta a espera.
  - **Mutante:** tirar a chamada.
  - **Classe:** localizada.
- **AUD-D1:** guarda em `RecordListedPageCopies` (pular e contar quando `command_stager.Open()` ou
  `RenderPages::playing_packet != 0`), mais a frase no doc.
- **AUD-D2:** comentário no header do `Table`.
- **AUD-D3:** `complete` passa a `false` quando uma peça da página não tem buffer, e o teste continua.
- **AUD-D4:** apagar o `Clear()` sem chamador das três tabelas e os comentários que prometem um ciclo de vida que
  não existe.
- **AUD-D5:** a frase da interferência no log do `verify` do BC-U1.
- **AUD-D6:** regra registrada no `tools/README.md`: mudança de padrão roda o `back-stats-harness`.
- **AUD-D7:** `ASSERT` no lugar do retorno silencioso.
- Tudo num commit mecânico, separado do AUD-B1.

**Revisão:** o delta de `L4-0`/`L4-1` volta ao revisor (32.50) em rodada única. O AUD-B1 e o lote mecânico das
`AUD-D` vão já ao codador (classe localizada/mecânica: revisão do diff).
### 32.54 Parecer do delta do Lote 4 (32.53) sobre `e9b1349` (revisor, 2026-11-21; rodada única)

**Veredito:** `L4-0` e `L4-1` **aprovados** — os três [B] de 32.50 (registro) estão fechados, e o item 2 de
`inbox/coder.md` fica liberado. [B] abertos: **`AUD-B1-B1`**, no fechamento do `AUD-B1`, que já está liberado no item 1
da mesma caixa: aquele commit não deve entrar antes do delta curto abaixo; o Lote 4 não espera por ele.

**Fechados**
- **`L4-B1`:** a decisão passa a ser `SamplesPostBudget::RefreshIfCaughtUp(caught_up, pressure)`, em `render_view.h`,
  que o `frame-stats-harness` compila (`src/tests/video_core/render_view.cpp`). Os dois mutantes (tirar a chamada;
  `caught_up` fixo em `false`) agora têm onde cair, e o caso com o R em dia e o ledger mexido por fora os mata, porque
  a pressão entra por um invocável que o teste controla. O que sobra em `vk_rasterizer.cpp` é repasse de um `bool` e de
  um lambda.
- **`L4-B2`:** o balde `post entry` antes do `Configure` torna verdadeira a frase de 32.49: entre ele e o
  `Mark(Setup)` (`vk_graphics_pipeline.cpp:1420`) só fica o começo do `ConfigureImpl`, e a espera de vaga, o
  `CatchUpRender(DescriptorRoom)`, o `CurrentGraphicsPipeline`, o `CaptureHandles` e a trava passam a ter dono. A
  contagem dupla com a linha por site está declarada, e o `prepare draw` está dito como segue.
- **`L4-B3`:** melhor do que as três saídas que eu pedi — a invariante de 32.7 não é mais tocada. Conferi a aritmética
  da nova regra e ela se sustenta: com `reports > Margin` e `slices > Margin` exigidos e descontados como hoje, o tail
  real fica em `MaxReports - reports_now ≤ MaxReports - 1` e `MaxSlices - slices_now ≤ MaxSlices - 1`, logo
  `ReportsFull` e `Slices() == MaxSlices` são **inalcançáveis no R** (`sample_segments.h:364-378`, `:405-417`,
  `:419-427`): draw, clear e reset nunca selam lá, e o "tail cheio" sai com razão. Sobra o cruzamento, que é o único
  selo que o R já faz hoje — então o `Checkpoint` no R, com a fila de descritores de compute compartilhada
  (`vk_compute_pass.cpp:486-509`), não ganha caso novo, como o delta diz. E todo cruzamento real é cobrado, porque o
  tail real é subconjunto do superconjunto. O contador por causa substitui a prova que não enxergava nada.

**[B] AUD-B1-B1 — o teste do `AUD-B1` não tem onde cair (mesma classe do `L4-B1`).** O delta manda
"caso no `frame-stats-harness` (acerto em modo `Accurate` conta a espera)", mas o acerto mora em
`BufferCache<P>::GeometryBinding` (`buffer_cache.h:2180-2206`), e **nenhum harness compila `buffer_cache.h`**: o
`frame-stats-harness` compila só o header puro `geometry_binding_memo.h` (`src/tests/video_core/geometry_binding_memo.cpp:10`),
que não conhece `FindBuffer`, a configuração de fences nem a espera; o único caminho que leva corpo real de
`buffer_cache.h` a um teste é o `extract_hooks.py` do `gpu-written-lists-harness`, e ele extrai seis corpos nomeados,
nenhum deles este (`tools/README.md`, linha do harness). Como está, o codador para por lacuna de contrato ou escreve um
teste do memo puro que **passa com e sem a correção** — a ressalva que `roles/reviewer.md` 2 manda rotular [B]. Fecha
com uma destas, dita no doc: (a) a decisão vira predicado puro em `geometry_binding_memo.h` (por exemplo
`NeedsWriteSync(bool accurate_fences, bool has_buffer)`, ou o `Find` devolvendo um veredito que a carrega), com caso e
mutante em `geometry_binding_memo.cpp`; (b) o corpo do `GeometryBinding` entra no `extract_hooks.py` com um
`SynchronizeBufferWrites` substituto que conta; ou (c) o delta diz que a correção fica **sem teste automático**, por
quê, e o que a partida no Windows tem de mostrar no lugar. Recomendo (a), pela simetria com o `L4-B1`.

**[D]**
- **`L4-D10` (o contador novo não cobre todo `Checkpoint`):** as quatro causas (`cross`, `full`, `slices`, `reset`)
  deixam de fora os outros dois chamadores — o `Presync` (`vk_query_cache.cpp:364-367`) e o ramo de banco
  (`:250-258`) —, então a frase "os outros três são 0 por contrato" não cobre tudo o que pode selar. Os dois são
  inalcançáveis no R hoje (o `PostsQuery` recusa postar report de fence com fences atrasados, e a folga de
  `bank_slots` impede o ramo de banco), mas é exatamente o ponto do `L4-B3`: a prova tem de ver todos os sítios. Peço
  uma quinta causa `other` por sítio, e o orçamento de log do `Drain` (`:557-564`) nas causas que valem 0 — `cross`
  não loga, que é o esperado.
- **`L4-D11` (`Pressure()` deixa de ser `const`):** o `Retire()` que o `L4-D6` pede torna `Pressure()`
  (`vk_query_cache.cpp:219`) e `QueryCacheRuntime::SamplesPressure()` (`vk_query_cache.h:63`) não-`const`; é mecânico,
  e fica dito aqui para o codador não parar nisso. `Retire()` a partir do E com o R parado é seguro (já é feito no
  `Prepare` e no `Presync`, e o que a thread de fence toca do caminho é atômico).
- **`L4-D12` (regiões copiadas onde não servem):** só o caminho do report usa o superconjunto, mas o
  `RefreshIfCaughtUp` dentro de `TryReserveDraw`/`Clear`/`Reset` copia as 64 regiões igual. Custo pequeno
  (~1 KiB por operação, ~0,02 ms/quadro na taxa de 32.48), mas é desperdício puro: copiar as regiões só quando o
  chamador for o report, ou guardá-las por referência ao ledger com o R parado.
- **`L4-D13` (o balde novo pede o nome no mesmo commit):** `DRAW_NAMES` (`back_thread_stats.cpp:57`) é
  `std::array<const char*, DrawCount>`, então um enumerador novo sem a string deixa um `nullptr` que o
  `fmt::format` da linha (`:233`) consome — e, ao contrário do `DRAIN_NAMES` (`:71`), não há `static_assert`. Com a
  regra que o próprio 32.53 registra para o `AUD-D6`, o `back-stats-harness` pega; um `static_assert` de nenhum nome
  nulo fecha de vez.

**Fora do diff:** o "Pare se" do item 1 (`slot_buffers[kept->buffer_id]` apagado com o mesmo `binding_epoch`) já está
respondido: o único `slot_buffers.erase` é o do `DeleteBuffer` (`buffer_cache.h:3521`), que faz `++binding_epoch` na
entrada (`:3451`), e todos os caminhos de apagamento passam por ele (`:153`, `:2073`, `:2963`). Acerto do memo implica
buffer vivo; o codador não precisa parar nisso.

**Rodou:** só leitura — 32.53, 32.49, o registro de 32.50 e 32.7, `render_view.h`, `sample_segments.h`,
`vk_query_cache.cpp/h`, `vk_rasterizer.cpp`, `vk_graphics_pipeline.cpp`, `back_thread_stats.cpp/h`, `buffer_cache.h`,
`geometry_binding_memo.cpp`, `tools/*/run.sh`, `extract_hooks.py` (lista de corpos). **Não rodou:** harness, mutantes,
`msvc-check` (não há código no delta); Windows. Nada medido.

### 32.57 Delta sobre 32.54: teste do `AUD-B1` e `L4-D10`..`D13` (revisor no lugar do planejador, 2026-11-21; sobre `f0859f64`)

Conferido: nenhum harness compila `BufferCache<P>::GeometryBinding`; o `extract_hooks.py` só leva os ganchos de
escrita da CPU (`NAMES`, :18). `AUD-B1-B1` procede.

- **`AUD-B1-B1`, saída (a):** em `geometry_binding_memo.h`, predicado puro
  `[[nodiscard]] constexpr bool NeedsWriteSync(bool accurate_fences, bool has_buffer) noexcept`
  (`accurate_fences && has_buffer`). O acerto de `GeometryBinding` faz
  `if (G::NeedsWriteSync(Settings::IsGPUFenceBehaviorAccurate(), static_cast<bool>(kept->buffer_id))) SynchronizeBufferWrites(slot_buffers[kept->buffer_id]);`.
  Caso e mutantes em `geometry_binding_memo.cpp` / `geometry-binding-memo-mutants.py`: as quatro combinações, mais os
  mutantes "sempre falso" e "ignora `has_buffer`".
  - **Resíduo declarado:** a chamada em `buffer_cache.h` fica sem teste que a derrube. Quem a prova é o `msvc-check`
    (compila) e a leitura do diff.
  - **Pare se da 32.53, respondido em 32.54:** acerto do memo implica buffer vivo. O codador não precisa parar nisso.
- **`L4-D10`:** quinta causa `other` no contador `samples seals in a posted packet`, por site (`Presync`, ramo de
  banco), e o orçamento de log do `Drain` nas causas que valem 0 (`full`, `slices`, `reset`, `other`). `cross` não
  loga.
- **`L4-D11`:** `Pressure()` e `QueryCacheRuntime::SamplesPressure()` deixam de ser `const`, por causa do `Retire()`.
- **`L4-D12`:** as regiões só são copiadas no `RefreshIfCaughtUp` chamado por `TryReserveQuery` (parâmetro
  `with_regions`). Os outros `TryReserve*` refrescam só os contadores; com isso o superconjunto marca "regiões
  desconhecidas", e o próximo report recarrega antes de reservar se o R estiver em dia, ou gasta 1 pacote se não
  estiver.
- **`L4-D13`:** nome do balde `post entry` em `DRAW_NAMES` no mesmo commit, mais
  `static_assert(std::ranges::none_of(DRAW_NAMES, [](const char* n) { return n == nullptr; }))`.

### 32.56 Relato: Lote 4, `L4-0` e `L4-1` (codador, 2026-11-21; `4cba9f81..648b357c`: L4-0 `15f27518`, L4-1 `648b357c`)

```text
Item: L4-0, L4-1 (32.49 com os deltas 32.53 e 32.57, L4-D10..D13). Commits: 2 de código (L4-0, L4-1). Relato: `draw-path-plan.md` 32.56.
Harnesses: frame-stats-harness: 455 casos / 899664 asserções, O2 + TSan + ASan/UBSan; back-stats-harness: 38 casos; query-segments-harness: 36 + 13 casos (sample_segments.h).
Mutações: render-view l40 6 de 6, l41 15 de 15 (com "cruzamento ignorado", "refresh removido", "caught_up fixo em false", "consulta sem regiões"), budget antigos 6 de 6; controle 0 de N.
msvc-check: 9 arquivos, 7 checados, 2 não checados (vk_rasterizer.{cpp,h}: libavcodec), 0 achados.
Não compilou na nuvem: vk_rasterizer.{cpp,h} (revisados à mão: aliases e ordem de declaração), vk_query_cache.cpp só por sintaxe, back_thread_stats.cpp fora do harness.
Só o Windows confirma: a linha `E waited for R (spin + sleep, ms/s) by site` e o balde `post entry`; `samples seals in a posted packet` com só `cross` acima de 0; a queda de `run on E for samples room` e do site `query`.
Custo esperado: L4-0 só com stats (dois `Stamp()` por espera); L4-1 por report postado (busca em até 64 regiões) e um refresh dos contadores quando o R está em dia (a cópia das regiões só no report, L4-D12).
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- `L4-0`: os sites "outros" são `packet slot` (`BeginPostedPacket`), `draw slot` (`TryPostDraw`), `progress cap`, `stream guard` (as duas esperas do `GuardStreamWrite`) e `parked for lent body` (`LendDraw`, o corpo incluído). O tempo é medido por `RenderView::WaitSpan`, puro, testado com relógio de teste. A linha sai pela `FormatWaits` (frame-stats); o `back-stats-harness` ganhou o caso do balde `post entry` na linha de spans e o `static_assert` de nome não nulo (L4-D13).
- `L4-1`: os `TryReserve*` recebem `caught_up` e a fonte; o `CatchUpRender` refresca sem regiões (L4-D12), e o primeiro report com o R em dia recarrega com elas. Regiões desconhecidas ou transbordo: todo report gasta pacote, como antes. A linha `Refresh` que zerava `region_count` sem regiões saiu (código morto: a pressão sem regiões já traz 0); mutante equivalente descartado.
- Seles no R por causa (L4-D10): `CheckpointFor` nos 5 sítios (`Prepare` → `slices`, banco → `other`, `ResetTail` → `reset`, `PrepareReport` → `full` ou `cross`, `Presync` → `other`); log de até 8 nas causas que valem 0; alarme da linha `Render thread` se alguma delas passar de 0.
- O teste diferencial roda o `Ledger` real com o lado do R como o streamer o usa, sem GPU (nada retira salvo quando o teste manda): 40 seeds × 3.000 operações, anel inicial com 2 a 6 vagas, tails de até 70 regiões; nenhum drain e `InFlight() < MaxPackets` após cada operação aceita; mais de 1.000 reports aceitos sem gastar pacote.
- Falha de forma: o assunto de `648b357c` tem 153 caracteres (limite 150; `docs_check --commits` acusa); já publicado, não reescrito.
- Surpresa: `ring_publish.cpp:181` (`idle_publishes > 0`, modo `back-idle`) falhou uma vez no build ASan e passou em duas repetições; depende do agendamento das threads, preexistente.

### 32.58 Parecer dos diffs de 2026-11-21: `AUD-B1`, `AUD-D1`..`D7`, `L4-0` e `L4-1` sobre `648b357` (revisor, 2026-11-21)

**Veredito:** `aprovado` (Item 1: `138fc34`, `9ccd881`; Item 2: `15f2751`, `648b357`). [B] abertos: nenhum.

- **Conferido (verificado no código):**
  - `AUD-B1` (`138fc34`): `GeometryBindingMemo::NeedsWriteSync` e a chamada em `BufferCache::GeometryBinding` (`buffer_cache.h`) batem com `FindBuffer`/`SynchronizeBufferWrites` (`buffer_cache.h`, `32.53` opção b e `32.57` saída a); resíduo declarado da chamada sem teste automático aceito conforme `32.57`.
  - `AUD-D1`..`D7` (`9ccd881`): todas as sete notas de `32.52`/`32.53` aplicadas; em `RecordListedPageCopies`, pular sob `unordered` após `TakePending()` mantém `entry.writes` adiantado em `ListPageCopies::Table` (`list_page_copies.h`), então `CanUseCopy` devolve `FallbackStale`/`FallbackNew` e nunca serve bytes antigos.
  - `L4-0` (`15f2751`): todos os pontos de espera de E por R em `render_thread=on` cobertos (`LendDraw`, `CatchUpRender`, `GateOnEngine`, `GuardStreamWrite`, `TryPostDraw`, `BeginPostedPacket`); `WaitSpan` não lê o relógio sem contador; `PostEntry` em `DRAW_NAMES` com `static_assert` (`L4-D13`).
  - `L4-1` (`648b357`): invariante de `32.7` preservada; `SamplesPostBudget::MayCross` e `ReportWidth` coincidem com `Ledger::TailCrosses` e `PrepareReport` (`sample_segments.h`, `vk_query_cache.cpp`); `RenderThread::CaughtUp()` usa `memory_order_acquire` (`render_thread.h`), garantindo visibilidade segura do `ledger` e do `Retire()` em `Pressure()`; todos os 5 sítios de `Checkpoint()` passam por `CheckpointFor` com log e alarme nas causas de defeito (`L4-D10`); teste diferencial cobre 40 seeds × 3.000 operações contra o `Ledger` real. A rodada Windows `824fb44` (`critical-path-study.md` 1, medido) confirmou `samples seals in a posted packet` com `full 0, slices 0, reset 0, other 0`, `skipped inside a posted packet or a draw scope` em `0/s` e queda de 57% em `run on E for samples room`.
- **[D] `L4-D14` (`L4-1`, interação de `L4-D12` com o padrão `Draw → Report`):** `TryReserveDraw`/`Clear`/`Reset` com R em dia chamam `RefreshIfCaughtUp(true, pressure, false)`, o que zera `regions_known` (`render_view.h`). Quando E posta o draw e o `CounterReport` chega em seguida com R ainda executando esse draw (`caught_up == false`), `TryReserveQuery` encontra `regions_known == false` e gasta 1 pacote conservadoramente mesmo sem cruzamento (verificado no código; hipótese de que explique parte dos ~800/s `run on E for samples room` que restaram em `824fb44` com `cross 0/s`). Alternativa: preservar o superconjunto em `Refresh(false)` quando o número de reports do tail não subiu, ou aguardar `PD2-CARRY`.
- **[D] `L4-D15` (`L4-1`, duplicatas em `room.regions`):** `TryReserveQuery` (`render_view.h`) e `Pressure(true)` (`vk_query_cache.cpp`) inserem `{address, width}` sem deduplicar; 65 reports repetidos no mesmo endereço marcam `regions_overflow = true` e fazem cada report seguinte gastar 1 pacote (conservador, sem risco de correção; verificado). Alternativa: ignorar `{address, width}` já presente em `regions[0..region_count)`.
- **[D] `AUD-D8` (`AUD-D1`, `copy_skipped_unordered` sem alarme fora de stats):** `RecordListedPageCopies` só conta `copy_skipped_unordered` com `BackStats::Enabled()` e sem `LOG_ERROR` nem alarme na `STATS_LINE` (`buffer_cache.h`, `back_thread_stats.cpp`). Hoje é 0 (`824fb44`/`103534`, medido); se compute ou mesh forem postados no futuro, um `LOG_ERROR` com orçamento ou alarme na linha evita que passe despercebido sem stats.
- **[D] `L4-D16` (forma):** o assunto de `648b357` tem 153 caracteres (limite 150; já registrado em `32.56`).
- **Fora do diff:** nada.

**Rodou:** só leitura dos 4 diffs (`138fc34`, `9ccd881`, `15f2751`, `648b357`) e do código ao redor (`buffer_cache.h`, `list_page_copies.h`, `geometry_binding_memo.h`, `uniform_stream_reuse.h`, `vk_buffer_cache.h`, `render_view.h`, `render_thread.h`, `sample_segments.h`, `vk_query_cache.cpp/h`, `vk_rasterizer.cpp/h`, `back_thread_stats.cpp/h`, `src/tests/video_core/render_view.cpp`). **Não rodou:** harnesses, mutantes e `msvc-check` (já rodados e relatados pelo codador em `32.55` e `32.56`, sem alteração de código); Windows (`824fb44` já rodou para `L4-0`/`L4-1`/`AUD-D1`, falta partida com fences `Accurate` para `AUD-B1`).
### 32.59 Segunda revisão independente dos diffs de 2026-11-21 (revisor adicional, 2026-11-21; sobre `4e54748`)

Releitura dos quatro diffs (`138fc34`, `9ccd881`, `15f2751`, `648b357`) feita sem partir do 32.58, a pedido do usuário.
**Veredito: concordo com o `aprovado` de 32.58** — reconferi as premissas que decidem e nenhuma caiu. Aqui fica só o
que 32.58 não tem; o que coincide está lá (um fato, um lugar), inclusive a interação de `L4-D12` que os dois acharem
por caminhos diferentes.

**Conferido por conta própria (verificado, não repete 32.58):** a aritmética que mantém a invariante de 32.7 fecha com
os números do código — exigir `reports > Margin` e `slices > Margin` deixa o tail real em `MaxReports - reports_now` e
`MaxSlices - slices_now`, logo `ReportsFull` e `Slices() == MaxSlices` são inalcançáveis no R e só o cruzamento sela
lá; o `report_width` passado em `TryPostQuery` é o `ReportWidth(HasTimeout)` que o `CounterReportAt` usa, 8 ou 4, não
os 16 da marca; o `playing_packet` é `thread_local` (`render_pages.h:158`), então a guarda do `AUD-D1` no E só vê o
`CommandsOpen()`, como pretendido; e o `NULL_BUFFER_ID{0}` é **verdadeiro** em `operator bool`
(`common/slot_vector.h:31`), então o `!= NULL_BUFFER_ID` do `AUD-B1` corrige o `static_cast<bool>` que 32.57 pedia —
fica dito para ninguém "consertar" de volta, já que o predicado puro recebe um `bool` e o teste não distingue.

**[D] `L4-D17` (a alternativa de `L4-D14` não é segura como está).** 32.58 sugere "preservar o superconjunto em
`Refresh(false)` quando o número de reports do tail não subiu". Não serve: um selo no E esvazia o tail e `n` reports
novos o devolvem à mesma contagem com **outras** regiões, e aí o superconjunto velho perde região que o tail real tem
— o cruzamento real deixa de ser cobrado, que é exatamente o que o limite superior existe para impedir. Saídas sãs:
(a) carregar as regiões em **todo** `Refresh` (o desenho original de 32.49); ou (b) o `Ledger` ganhar uma geração de
tail, subida em `AddReport` e em `Seal`, na chave do que foi preservado. Recomendo (a), e o custo é o argumento: o
`SamplesPressure` tem o `std::array<SampleRegion, 64>` por valor, então `Pressure(false)` já zera e copia ~1 KiB a
cada chamada e só poupa o laço de preenchimento — pelo meu teto de 32.50 (registro), ~0,02 ms/quadro contra os
0,8–1,2 ms que o item persegue. Com `cross 0/s` medido em `824fb44`, hoje não se distingue "o superconjunto não
ajuda" de "o superconjunto quase nunca está armado"; pedir também `reports sem pacote / reports` na linha.

**[D] `L4-D18` (`L4-0`, o sítio `progress cap` não é o `ProgressCap`).** O `TimedWait` está na espera de
`RasterizerVulkan::GateOnEngine` (`vk_rasterizer.cpp:1413`); o `ProgressCap` (`:1425`) não tem `WaitPlayed` próprio —
ele alcança por `CatchUpRender(Other)`, que a linha já conta em `catch_up_wait_ticks`. O enumerador, o comentário e o
nome impresso dizem `progress cap`, então a linha que vai escolher o próximo desenho aponta para a função errada. O
tempo medido está certo; é o rótulo. Pedir `engine gate`. **Retirada:** a origem é minha — o `L4-D7` de 32.50
(registro) citou `:1396` como `ProgressCap`, e era o `GateOnEngine`.

**[D] `L4-D19` (arranjos dimensionados por literal e alarme por índice).** `other_wait_ticks` e
`samples_seals_posted` são `std::array<..., 5>` no `CheckSnapshot` e no `CheckCounters` (`render_view.h:1253`, `:1255`,
`:1288`, `:1289`), e `OtherWaitNames`/`SealCauseNames` também usam o literal 5 — os `static_assert` comparam os nomes
com o `Count`, então acrescentar um enumerador **e** o nome passa pelos dois e transborda os contadores (escrita fora
da faixa, em silêncio). Os `enum` estão declarados depois das duas estruturas, que é o que forçou o literal: mover os
`enum` para cima e dimensionar tudo por `Count` fecha. No mesmo espírito, o `seal_alarm`
(`back_thread_stats.cpp:301`) soma os índices 1 a 4 em vez de usar o `SealOnRenderIsDefect`, então reordenar o `enum`
inverte o alarme sem avisar.

**Fora do diff:** nada além do que 32.58 lista. O quadro do topo fica como está (`aprovado` por 32.58); esta seção não
muda estado.

**Rodou:** só leitura dos quatro diffs e do código ao redor, mais os `run.sh` dos harnesses e a lista de corpos do
`extract_hooks.py`. **Não rodou:** harnesses, mutantes e `msvc-check` (rodados e relatados em 32.55 e 32.56, sem
mudança de código desde); Windows. Nada medido; os números de `824fb44` que cito são os de 32.58 e do
`critical-path-study.md`.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.
