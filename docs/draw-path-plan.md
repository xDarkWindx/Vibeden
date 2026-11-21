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
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional (26.2); PD-2 E1–E3 `aprovado`; E4 `aprovado` (B8 fechado, 29.21); **E4e (`handle_tables`) `bloqueado` (PD2-E4e-B1, 31.2); E5 `aprovado` (B1 32.5; B3/B4' 32.9); AUD-B1/AUD-D1..D7 e Lote 4 (`L4-0`/`L4-1`) `aprovado` (32.58, 32.59); Bloco Crítico 1 (`PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) `em desenho` (32.60)** | 24, 29, 31, 32 |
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

### 32.60 Desenho do Bloco Crítico 1 (`PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) e decisão dos `[D]` de 32.58–32.59 (planejador, 2026-11-21; sobre `95a660b`, rascunho para revisão em rodada única)

**Classe:** `contrato` (`PD2-SYNC-DIRTY` e `PD2-CARRY`), `localizada` (`PD2-RT-MEMO`), `mecânica` (`BC1-0`). **Meta do bloco (`critical-path-study.md` 6):** cortar `Park` de `138 ms/s` (`6,43 ms/f`) e o imposto de pacotes/sync/RT em `E` (`-4,5 a -6,0 ms/f` em `E` + `-0,5 ms/f` em `R`), sem mudar nenhum padrão fora de `render_thread=on` (que segue padrão `off`).

#### 1. Decisão sobre os `[D]` de 32.58 e 32.59 (todos verificados no código)

| Nota | Decisão | Motivo e grau |
| --- | --- | --- |
| `L4-D14` (32.58) + `L4-D17` (32.59) | **entra em `PD2-SYNC-DIRTY` (opção (a) de `L4-D17`)** | Verificado (`render_view.h:1057-1082`, `vk_rasterizer.cpp:1345`): a alternativa de `L4-D14` é insegura após selo em `E`. Com o refresh preguiçoso de `PD2-SYNC-DIRTY` (`MarkCaughtUp`), `CatchUpRender` deixa de chamar `SamplesPressure`, e `RefreshIfCaughtUp` sempre carrega regiões (`with_regions = true`), reduzindo o total de chamadas e armando o superconjunto no padrão `Draw → Report`. Entra o contador `samples_reports_no_packet` em `FormatSamplesSeals` (`L4-D17`). |
| `L4-D15` (32.58) | **entra em `PD2-SYNC-DIRTY`** | Verificado (`render_view.h:1104`, `vk_query_cache.cpp:221`): deduplicar `{address, width}` em `regions[0..region_count)` evita `regions_overflow` em 65 reports repetidos no mesmo endereço; custo desprezível (laço já percorrido em `MayCross`). |
| `L4-D18` (32.59) | **entra em `BC1-0`** | Verificado (`vk_rasterizer.cpp:1414`, `render_view.h:1516`): o `TimedWait` é em `GateOnEngine`, não em `ProgressCap`. Renomear `OtherWait::ProgressCap` → `OtherWait::EngineGate` (`"engine gate"`). |
| `L4-D19` (32.59) | **entra em `BC1-0`** | Verificado (`render_view.h:1252-1255, 1288-1289`, `back_thread_stats.cpp:301`): mover `enum class SealCause` e `OtherWait` acima de `CheckSnapshot`/`CheckCounters`, dimensionar tudo por `Count` (zero literal `5`) e calcular `seal_alarm` via `SealOnRenderIsDefect`. |
| `AUD-D8` (32.58) | **entra em `BC1-0`** | Verificado (`buffer_cache.h:2744`): adicionar `LOG_ERROR` com orçamento (primeiros 8 / potências de 2) em `copy_skipped_unordered` mesmo sem `BackStats::Enabled()` (branch `[[unlikely]]`, custo zero no caminho comum). |
| `L4-D16` (32.58) | **aceito sem ação** | Assunto de `648b357` (153 chars) já publicado; não se reescreve histórico no `dev`. |

#### 2. Aproveitar a obra (`docs/roles/planner.md` 2)

Otimizações já documentadas para esta área (`perf-ledger.md` 6, `findings.md`, `critical-path-study.md` 4):
- **`FRITCHII_ONEF_CARRY_OPS`** (`xFritchx` `one_follower.cpp:386-469`): **entra agora** como porte próprio melhorado (`PD2-CARRY`).
- **`FRITCHII_ONEF_POST_IDLE` (`PD2-WFI`, `1,48 ms/f`)** e **`FRITCHII_ONEF_UNLEND` Mesh (`RT-M1`, `1,42 ms/f`)**: **ficam para o Bloco Crítico 2** (`critical-path-study.md` 6) para manter cada lote isolado e bissectável.
- **`LW-2b` (`-2,5 a -3,5 ms/f`)**, **`C3-E4` (`-3,0 a -4,5 ms/f`)**, **`BC-U2` (`UBO_KEEP`)**: **ficam para o Bloco Crítico 3** (fronteira `F ↔ E` e buffer cache, outra área).
- **`CounterReportAt` sem alocação `std::function` (`perf-ledger.md` 6 item 2, `0,59 ms/f` em `R`)** e **`TC-M1` (`5,14 ms/f` em `R`)**: **ficam para o Bloco Crítico 4** (`R` já faz `17,0 ms/f`, fora do gargalo até `E` cair abaixo de `18 ms/f`).
- **Itens fora do caminho crítico** (`CPUCore_0`, `VulkanWorker`, sítios de `CatchUpRender` já zerados): **não se aplicam** (Protocolo Anti-Ciclo, `critical-path-study.md` 6).

#### 3. Desenho dos 4 commits do Bloco Crítico 1

##### Commit 0 — `BC1-0` (mecânica): higiene de 32.58–32.59 (`L4-D18`, `L4-D19`, `AUD-D8`)
- `render_view.h`: declarar `enum class SealCause` e `enum class OtherWait` (com `EngineGate` / `"engine gate"` no lugar de `ProgressCap`) **antes** de `CheckSnapshot` e `CheckCounters`; substituir os 4 literais `5` por `static_cast<std::size_t>(...::Count)`.
- `back_thread_stats.cpp:301`: calcular `seal_alarm` iterando `0..SealCause::Count` com `SealOnRenderIsDefect`.
- `buffer_cache.h:2744`: emitir `LOG_ERROR` com orçamento (primeiros 8 e potências de 2) quando `RecordListedPageCopies` pular produtor sob `unordered`, independente de `BackStats::Enabled()`.
- Atualizar `src/tests/video_core/render_view.cpp` para `"engine gate"`.

##### Commit 1 — `PD2-SYNC-DIRTY` (contrato): pular `SyncViewEngine` e `SamplesPressure` redundantes em `CatchUpRender` + `L4-D14`/`L4-D15`/`L4-D17`
- **Problema verificado (`824fb44e` perfil CPU `GPUBack`, `vk_rasterizer.cpp:1339-1368`):** `AccelerateInlineToMemory` (engine `Upload`, sem tocar `Maxwell3D`) chama `CatchUpRender(BlitCopy)` em rajadas com `R` já em dia, queimando **`4,69%` de `E` (`1,70 ms/f`)**: `2,32%` em `RenderViewState::Fill` (`0,85%` em `Pack<3584>` varrendo 56 `u64` vazios), `0,85%` em `SamplesPressure(false)` e `0,81%` em `ApplyViewUpdate` (`0,55%` `memcpy`).
- **Mecanismo (exato, zero relaxamento):**
  1. **Fast-path em `RenderView::Pack` (`render_view.h:218`):** se `!seed && written.Count() == 0`, preenche `out.count = 0; out.overflow = false; out.seed = false; out.raised = {};` e retorna sem varrer nem zerar `written.bits` (448 B).
  2. **Guarda exata de `SyncViewEngine`:**
     - Em `Maxwell3D` (`maxwell_3d.h`, `maxwell_3d.cpp`): contador `u64 view_epoch{1}` incrementado em toda entrada que pode mutar qualquer campo lido por `RenderViewState::Fill` (`CallMethod`, `CallMultiMethod`, `ApplyQuietMacroWrite`, `SetConditionState`, `NoteDirectWrite`, `NoteHleMacroFields` e `ProcessDirtyRegisters`).
     - Em `render_view.h`: função pura `constexpr bool ShouldSyncView(bool r_was_caught_up, bool synced_at_catchup, bool same_bound, bool same_epoch, bool need_seed, bool hle_writing, std::size_t written_count, bool any_forwarded_flag) noexcept`: só retorna `false` quando **todas** as condições garantem que `bound` não mudou desde o último `SyncViewEngine()` feito com `R` em dia (`r_was_caught_up && synced_at_catchup && same_bound && same_epoch && !need_seed && !hle_writing && written_count == 0 && !any_forwarded_flag`).
     - Em `RenderViewState`: guarda `synced_at_catchup`, `synced_bound`, `synced_epoch`. Seta `synced_at_catchup = true` ao fim de `SyncViewEngine()` (com `R` em dia); limpa para `false` em `AttachViewEngine`, `TryPostDraw`, `EndPostedPacket` e `LendDraw`.
     - Em `CatchUpRender` (`vk_rasterizer.cpp:1343`): passa `was_caught_up` (medido antes do `WaitPlayedSlept`); se `ShouldSyncView(...)` for `false`, pula `SyncViewEngine()` e conta `RV::checks.sync_view_skipped` (sob `BackStats::Enabled()`). Nota: `state_tracker` já aponta para `v.engine->dirty.flags` (`vk_rasterizer.cpp:1388`), e qualquer flag encaminhada levantada em `bound->dirty.flags` é pega por `any_forwarded_flag`.
  3. **Refresh preguiçoso do `SamplesPostBudget` + `L4-D14`/`L4-D15`/`L4-D17`:**
     - `SamplesPostBudget` ganha `bool needs_refresh{false}` e `void MarkCaughtUp() noexcept { valid = true; needs_refresh = true; }`.
     - `CatchUpRender` chama `samples_budget.MarkCaughtUp()` em vez de `samples_budget.Refresh(query_cache_runtime.SamplesPressure(false))` (0 chamadas a `SamplesPressure` em rajadas de `AccelerateInlineToMemory`).
     - `RefreshIfCaughtUp(bool caught_up, Pressure&& pressure)` (sem parâmetro `with_regions` — sempre `true`, opção (a) de `L4-D17`!): se `valid && caught_up`, chama `Refresh(pressure(true))` (que limpa `needs_refresh = false`). Se `!valid || needs_refresh` (invariante defensivo caso chegue com `!caught_up`), `TryReserve*` retorna `false`.
     - Deduplicação (`L4-D15`): em `SamplesPostBudget::TryReserveQuery` (`render_view.h:1104`) e `SamplesStreamer::Pressure` (`vk_query_cache.cpp:221`), ignorar `{address, width}` já presente em `regions[0..region_count)`.
     - Contador `samples_reports_no_packet` (reports aceitos em `TryReserveQuery` sem gastar pacote) impresso em `FormatSamplesSeals` (`L4-D17`: `reports without packet X/Y`).
- **O que não muda:** nenhuma mudança fora de `render_thread=on`; invariante de `32.7`/`L4-1` preservada.
- **Testes e mutantes:** `render_view.cpp` (todos os ramos de `ShouldSyncView`, `Pack` vazio sem tocar `bits`, `MarkCaughtUp` + `needs_refresh` com `caught_up` falso, deduplicação de 65+ reports iguais, `L4-D17` `Draw → Report` sem perder regiões, teste diferencial de 40 seeds).

##### Commit 2 — `PD2-RT-MEMO` (localizada): cache por geração em `NoteRenderTargets` + `RenderTargetKey` enxuto
- **Problema verificado (`824fb44e` perfil CPU `GPUBack` + `103343` log, `vk_rasterizer.cpp:521-620`):** `NoteRenderTargets` consome **`3,38%` de `E` (`1,23 ms/f`)**: `2,55%` em `GetSubmappedRange` + `MarkRenderTarget` nos **`2.403/s` misses** (`3.462 segmentos/s`) quando o jogo alterna entre conjuntos de RTs já marcados na mesma `CommandMapGeneration()`, e `0,62%` em `memcmp` nos 8 slots de `regs.rt` durante os `~58.000/s` hits.
- **Mecanismo (exato, zero relaxamento — `Marks::MarkRenderTarget` é sticky por página de dispositivo):**
  1. Em `render_pages.h`: classe pura `MarkedRangeCache` (64 entradas, endereçamento direto por hash de `(memory, gpu_addr, size)`, ~1,5 KiB no L1) associada a `uint64_t generation`. `Prepare(generation)` zera a tabela só quando `generation` muda; `Contains(memory, addr, size)` verifica hit; `Insert(memory, addr, size)` registra faixa já marcada.
  2. Em `PostedDraws::NoteRenderTargets` (`vk_rasterizer.cpp:554`):
     - No caminho rápido (`rt_key.Matches`), `RenderTargetKey::Matches` compara primeiro `rt_control`, `zeta_enable`, `msaa`, depois só `regs.rt[0..min(rt_control.count, NumRenderTargets))` e só `zeta`/`zeta_size` se `zeta_enable != 0` (`Take` copia o mesmo conjunto ativo).
     - No miss do `rt_key`, chama `rt_cache.Prepare(generation)`. Para cada RT ativo e Zeta, se `rt_cache.Contains(&memory, addr, size)`, pula `GetSubmappedRange` e `MarkRenderTarget` (conta `rt_mark_range_hits` sob `BackStats`). Faixas traduzidas são acumuladas num array local de até 9 entradas (`pending_ranges`) e só inseridas em `rt_cache` **após** `!uncertain && RP::GuardStable(generation, memory.CommandMapGeneration())` — garantindo que nenhum remap concorrente polua o cache da geração!
- **O que não muda:** semântica de `macro_query_reads=stale` e `rt_marking_uncertain` (qualquer faixa incerta ou remap continua marcando `rt_marking_uncertain = true` sem inserir no cache).
- **Testes e mutantes:** `render_view.cpp` (`[render-pages]`): hit, miss, colisão, invalidação ao mudar `generation`, não-inserção quando `GuardStable` falha.

##### Commit 3 — `PD2-CARRY` (contrato): `CounterReset` e `CounterReport` carregados no próximo pacote (porte próprio melhorado de `xFritchx` `FRITCHII_ONEF_CARRY_OPS`)
- **Problema verificado (`103343` + perfil `824fb44e`):** `CounterReset` (`54,3k/s`) e `CounterReport` (`54,7k/s`) consomem `109k/s` dos `172,5k/s` pacotes no anel de 64 slots (`64%` do anel), causando `32,3 ms/s` (`1,52 ms/f`) de `Park` em `packet slot` + `draw slot`, mais `2,21%` de `E` em `RenderViewState::Fill` e `1,86%` de `R` em `ApplyViewUpdate`, embora nenhuma das duas operações leia `view_engine` (`query_cache.h:227-340`, verificado).
- **Melhoria sobre `xFritchx` (`one_follower.cpp:386-469`):** em vez de buffer de bytes não tipados + ponteiros de função + duplo `memcpy`, usamos fila tipada pura `RenderView::CarriedQueue<8>` em `render_view.h` com `CarriedOp { CarriedKind kind; CarriedQueryArgs query; }` por valor em `PostedSlot`.
- **Contrato completo de bordas e invariantes:**
  1. **Quem viaja:** apenas `TryPostReset` (`QueryType::ZPassPixelCount64`) e `TryPostQuery` (`ZPassPixelCount64` filtrado por `RV::PostsQuery`). Ambos continuam validando `samples_budget.TryReserve*` e (para `Query`) chamando `posted_draws->marks.MarkQuery(device_addr, has_timestamp ? 16 : sizeof(u32))` **no momento do aceite em `E`** (preserva `32.7`/`L4-1` e `PD2-E5-B1`).
  2. **`HasUnplayedWork()` (invariante crítico de `SamplesPostBudget` e `GuardStreamWrite`):**
     - Definir `bool HasUnplayedWork() const noexcept { return !render_thread->CaughtUp() || !posted_draws->pending_carried.Empty(); }`.
     - Todas as chamadas a `samples_budget.TryReserve*` passam **`!HasUnplayedWork()`** como `caught_up` (se `pending_carried` não está vazio, `query_cache` ainda não executou essas ops, logo `RefreshIfCaughtUp` **não** pode sobrescrever as reservas já descontadas no orçamento!).
     - `GuardStreamWrite` (`vk_rasterizer.cpp:1480`) testa `!HasUnplayedWork()` em vez de `render_thread->CaughtUp()`: se um `Query` está em `pending_carried` numa página em que `E` vai escrever, a guarda **não** escapa cedo; ao dar `catch_up()` ou `remap_retry()`, após `WaitPlayed(Posted())`, chama `DrainCarriedOnEngine()` para que o report seja registrado antes de a escrita aterrissar (`PD2-E5-B1`).
  3. **Transporte e ordem em `R`:**
     - `TryPostDraw` e `EndPostedPacket` transferem `pending_carried` para `slot.carried` **somente depois** de todos os retornos antecipados (`return false`), imediatamente antes de `render_thread->Post(...)`.
     - Em `PlayDraw` e `PlayOutsideDraw`: `PlayCarried(slot)` executa `slot.carried[0..carried_count)` em ordem FIFO **antes** do corpo do pacote (`PrepareCounter`, `ClearOn`, etc.), com `RP::playing_packet = slot.number` e dentro de `RenderCap::Played`.
     - Novo `PacketKind::CarriedOnly` (usado só quando `pending_carried.Full()` ou em `FlushCarriedBeforeConsumed`): **não** chama `RenderViewState::Fill` em `E` nem `ApplyViewUpdate` em `R`, mas executa `PlayCarried(slot)` e `MaybeSubmitAfterPlay(slot.number)`.
  4. **Drenagem em `E` (`DrainCarriedOnEngine()`):**
     - Em `CatchUpRender` (`vk_rasterizer.cpp:1339`), após `WaitPlayedSlept(Posted())` (agora `R` está parado): se `!pending_carried.Empty()`, `E` executa `pending_carried` em ordem FIFO diretamente em `E` (zero pacote extra, zero wakeup de `R`!) **antes** de `samples_budget.MarkCaughtUp()` e **antes** de `capped_ticks.Advance(...)`.
     - Em `GateOnEngine` (`vk_rasterizer.cpp:1412`): após `WaitPlayed` (ou se `!pending_carried.Empty()`), chama `DrainCarriedOnEngine()` antes de `FlushPending`.
     - `BindChannel` e destrutor já passam por `CatchUpRender`.
  5. **Fronteira `E → Front` (`GpuSplit::StoreConsumed`):**
     - Hook estático `RenderThread::flush_carried_hook` em `render_thread.h` (mesmo padrão de `front_drain_hook`, instalado/removido em `vk_rasterizer.cpp:748, 947`), chamado por `GpuSplit::StoreConsumed` (`gpu_split.cpp:292`) **antes** de `consumed.store(position, std::memory_order_seq_cst)`.
     - Se `pending_carried.Empty()`, retorna em 1 ramo; senão posta `PacketKind::CarriedOnly` para `R`, garantindo que `WaitForRenderAtDrain()` (`gpu_split.cpp:345, 372, 412`) sempre execute todas as carried ops antes de retornar à Frente.
  6. **Contadores (`Render thread` line):** `carried ops` (`in draws`, `in clears`, `in other`, `alone`, `drained on E`) sob `BackStats::Enabled()`.
- **Testes e mutantes:** `render_view.cpp` (`CarriedQueue` FIFO/cheio/limpeza, `HasUnplayedWork` impedindo `RefreshIfCaughtUp` prematuro, teste diferencial estendido do `Ledger` com ops carregadas + drenagem em `E` + `CarriedOnly`), `msvc-check`.
- **Só o Windows confirma:** queda de `E waited for R` (`packet slot` + `draw slot` de `32,3 ms/s` → ~`0`), queda de `rt_mark_calls` (`2.403/s` → ~`0/s` em regime), `sync_view_skipped > 0`, `samples seals` com `full/slices/reset/other == 0`, e ganho líquido de FPS no Combo (`render_thread=on`) na sacada do Ocarina.
### 32.61 Parecer do desenho do Bloco Crítico 1 (32.60) sobre `d2f8bc8` (revisor, 2026-11-21; rodada única)

**Veredito:** `BC1-0`, `PD2-SYNC-DIRTY` e `PD2-RT-MEMO` **aprovados**; `PD2-CARRY` **bloqueado** por `BC1-B1`.
[B] abertos: **`BC1-B1`**. Os três pontos críticos do pedido foram conferidos no código; dois fecham, o terceiro
(ordenação da drenagem) é o [B].

**[B] `BC1-B1` (`PD2-CARRY`): a drenagem em `CatchUpRender` tem de ser incondicional, não "após o `WaitPlayedSlept`".**
O item 4 diz "em `CatchUpRender`, após `WaitPlayedSlept(Posted())` (agora `R` está parado)", e aquele `WaitPlayedSlept`
está **dentro** do `if (!render_thread->CaughtUp())` (`vk_rasterizer.cpp:1317`). Lido assim, uma entrada de catch-up com
o R **já em dia** — o caso comum logo depois de aceitar uma op carregada — não drena. Duas consequências, as duas
verificadas no código:
1. **Ordem de fluxo quebrada (imagem errada).** `LendDraw` (`:1258`) chama `CatchUpRender(LendDraw)` e em seguida roda o
   corpo no R. Com a fila carregada não vazia e o R em dia, o draw emprestado executa **antes** de um
   `CounterReport`/`CounterReset` aceito antes dele: o report passa a contar as amostras daquele draw. É o oposto do que
   o contrato de `PD2-E5-B1` protege, e o mesmo vale para as recusas de `TryPostClear`/`TryPostQuery`/`TryPostReset`, que
   caem em `CatchUpRender` e rodam no E.
2. **O orçamento recusa tudo.** Com `caught_up = !HasUnplayedWork()` (item 2), a fila não vazia mantém `caught_up`
   falso; como `MarkCaughtUp()` deixou `needs_refresh = true` e o `RefreshIfCaughtUp` só limpa com `caught_up`, todo
   `TryReserve*` cai no ramo "`!valid || needs_refresh` → `false`" até acontecer uma espera de verdade. Draw, clear,
   report e reset passam todos a empréstimo.
**Fecha quando:** o desenho disser que a drenagem roda no bloco `if (render_thread_on)` de `CatchUpRender` sempre que
`!pending_carried.Empty()`, com ou sem espera, **antes** de `MarkCaughtUp()` (o R está parado ali por construção: ou
estava em dia, ou a espera acabou); e um caso de teste em que um draw emprestado depois de uma op carregada executa a
op primeiro, com mutante que mova a drenagem para dentro do ramo da espera.

**Pontos críticos do pedido (verificado, `arquivo:linha`)**
1. **Mutação de `Maxwell3D` fora do `view_epoch` lida por `Fill`: não achei nenhuma.** O que o `Fill`
   (`vk_rasterizer.cpp:233-250`) lê é `regs.reg_array`, `dirty.tables`, `hle_writing`, `dirty.flags`,
   `state.shader_stages`, `draw_manager.draw_state`, `engine_state` e o estado de condição. Os escritores: `regs` só
   pelo funil `ProcessDirtyRegisters` (`maxwell_3d.cpp:515-527`, que já chama `written_words->Note`) e pelas exceções
   declaradas de `PD2-E3-B1` (`NoteDirectWrite`, `:464`, usado em `vk_rasterizer.cpp:4007`; `ApplyQuietMacroWrite`,
   `:458`); `state.shader_stages` só por `ProcessCBBind` (`:873`, despachado em `:587-595`); `engine_state` só pelas
   macros HLE (`macro.cpp:88, 95, 102, 118`), que rodam sob `CallMethod`; `draw_state` só dentro de `draw_manager.cpp`,
   e os índices inline por `ProcessInlineIndexMultiData`, que o `CallMultiMethod` chama **fora** do funil
   (`maxwell_3d.cpp:694-699`) — é exatamente por isso que o `CallMultiMethod` precisa estar na lista. `dirty.tables` é
   escrito em `vk_state_tracker.cpp:243` (montagem do canal), e não importa quando `written_count == 0`, porque só o
   `Pack` o consome. `dirty.flags` e `need_seed` não dependem do epoch: entram como entrada direta do
   `ShouldSyncView`, e como `r_only ⊆ Forwarded`, pular nunca deixa bandeira sem mover.
2. **`Pack` vazio no lugar certo.** O `PackAtDraw` chama `note_open_writer(written)` **antes** do `Pack`
   (`render_view.h:~196`), então avaliar `written.Count() == 0` dentro do `Pack` já vê os campos que
   `NoteHleMacroFields` acabou de anotar. Se o atalho estivesse no `PackAtDraw`, uma macro HLE perderia seus campos.
3. **`HasUnplayedWork()` nos sítios certos, e os que ficam de fora estão corretos.** Varri os nove usos de
   `CaughtUp()` em `vk_rasterizer.cpp`: `:1317` (catch-up, o [B]), `:1412` (`GateOnEngine`), `:1480` (guarda) e os
   quatro `TryReserve*` são os que o desenho troca; sobram `:1677` e `:1828`, os dois `capped_ticks.Arm`. Esses dois
   podem ficar com o `CaughtUp()` cru: o cap fala de selos de tick do E, e uma op carregada não carimba tick nenhum (o
   `MarkQuery` é marca de página). Mas isso tem de estar escrito: ver `BC1-D2`.
4. **`FlushCarriedBeforeConsumed` ordena certo.** O `StoreConsumed` roda no laço da trás, ou seja no E
   (`gpu_split.cpp:723, 727`), então o gancho pode postar; e como ele posta **antes** do `consumed.store(seq_cst)`, a
   Frente só vê `consumed >= position` (`:338, :366`) com o pacote já postado, e o `WaitForRenderAtDrain` seguinte o
   espera. Prender o flush ao `front_waiting` **não** funcionaria (a Frente pode marcar depois do teste), então o
   gancho em todo `StoreConsumed` é a forma certa — com o custo de `BC1-D1`.
5. **`PD2-RT-MEMO` é exato.** `Marks::MarkRenderTarget` é `fetch_or` e nunca limpa (`render_pages.h:81-86`): "a página
   que um dia teve um alvo sempre pede o R em dia". Logo o cache só evita **retraduzir**, e a inserção condicionada a
   `!uncertain && GuardStable` não pode gravar tradução de outra geração. No `RenderTargetKey`, `rt_control` (que
   carrega o `count`) fica no cabeçalho comparado, então encurtar a comparação aos RTs ativos não cria acerto falso.

**[D]**
- **`BC1-D1` (`PD2-CARRY`, o gancho devolve parte do ganho):** com `109k ops/s`, a fila raramente está vazia num
  `StoreConsumed`, e ele é chamado a cada 4096 palavras do anel **e** no fim de cada lote (`gpu_split.cpp:721-727`):
  cada um vira um pacote `CarriedOnly`. Pedir: no gancho, se `render_thread->CaughtUp()`, drenar no E em vez de postar
  (ordem preservada, zero pacote), e postar só com o R atrasado; e ler o contador `alone` antes de fechar o bloco — se
  não for pequeno, o item devolveu o que economizou.
- **`BC1-D2` (`PD2-CARRY`, "em dia" passa a ter dois sentidos):** o desenho troca quatro sítios e deixa dois
  (`capped_ticks.Arm`) sem dizer por quê. Escrever a lista completa dos leitores de `CaughtUp()` com a forma de cada um,
  como o item 2 faz para o orçamento; é o que impede o próximo item de trocar o sítio errado.
- **`BC1-D3` (`PD2-SYNC-DIRTY`, o `needs_refresh` tem um penhasco):** `AcrPath::FastPostEnd`
  (`vk_rasterizer.cpp:3572`) e o `PacketKind::FragmentBarrier` (`:3460`) **postam pacote sem tocar o orçamento**. Depois
  de um catch-up (`MarkCaughtUp`, `needs_refresh = true`), um deles posta, o R fica atrasado, e o próximo `TryReserve*`
  chega com `caught_up == false` e `needs_refresh` ainda em pé: recusa, com `samples_budget_refused` e um catch-up por
  operação até o próximo alcance — o custo que o bloco quer cortar. Pedir: `if (needs_refresh && CaughtUp())` refrescar
  no `BeginPostedPacket`, ou as duas vias refrescarem; e as taxas de `acr_fast_posted` e `posted_fragment_barriers` do
  log que já existe, antes de o codador começar. Não é [B] porque a recusa é conservadora e se cura no alcance
  seguinte.
- **`BC1-D4` (`PD2-SYNC-DIRTY`, o que o epoch realmente carrega):** para `regs` o epoch é redundante — o
  `written_count == 0` do próprio `ShouldSyncView` já cobre o funil. O epoch só é indispensável onde o `written` não
  chega: os caminhos especiais do `CallMultiMethod` (índice inline, const buffer) e o `engine_state` das macros HLE.
  Dizer isso no desenho, senão o próximo leitor apaga os `bump` "redundantes" ou acrescenta outros sem critério.
- **`BC1-D5` (`PD2-CARRY`, por que 8):** `CarriedQueue<8>` não traz justificativa. Com `109k ops/s` e 8 por pacote são
  ~13,6k pacotes/s no lugar de 109k; dizer isso e o custo do slot, para o A/B ter alvo.
- **`BC1-D6` (`PD2-RT-MEMO`, o cache sem medida própria):** `rt_mark_range_hits` só conta acerto. Pedir também o miss
  por colisão, separado do miss por geração nova: sem isso, 64 entradas com endereçamento direto não se justificam
  contra 32 ou 128.

**Fora do diff:** nada. **Classes:** confiro as de 32.60 (`BC1-0` mecânica, `PD2-RT-MEMO` localizada, as outras duas
contrato).

**Rodou:** só leitura — 32.60, `vk_rasterizer.cpp` (`Fill`, `ApplyViewUpdate`, `SyncViewEngine`, `CatchUpRender`,
`GateOnEngine`, `GuardStreamWrite`, `TryPost*`, ACR), `render_view.h` (`Pack`, `PackAtDraw`, `SamplesPostBudget`),
`render_pages.h` (`Marks`, `PoolMarks`), `maxwell_3d.cpp/h` (funil, `CallMultiMethod`, `ProcessCBBind`), `macro.cpp`,
`draw_manager.cpp`, `gpu_split.cpp` (`StoreConsumed`, os drenos), `vk_state_tracker.cpp`. **Não rodou:** harness,
mutantes, `msvc-check` (não há código); Windows. Nada medido: os números de 32.60 são do perfil de `824fb44e`, que não
reconferi.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.
