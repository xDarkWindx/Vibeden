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

## 31. PD-2 E4e: tabelas de handle postadas em `render_thread=on` — desenho fechado (planejador, 2026-11-19; sobre `71204fc`)

- **Problema (verificado):** em `vk_graphics_pipeline.cpp`, `GraphicsPipeline::CaptureHandles` recusa `desc.buffer_source.enabled || desc.index_program != ~0U || desc.count >= 16`. Na partida de 29.18, isso causou **11.500 empréstimos/s** (`handle_tables`, >90% dos empréstimos), reduzindo o avanço de E sobre R para ~2 draws.
- **Mecanismo:**
  1. Em `src/video_core/render_view.h` (puro): estender `HandleCapture` (ou tipo irmão no mesmo header) para guardar, além das palavras soltas, capturas de **blocos de tabela** (para `Kind::CbufArray` e `Kind::Table`, indexados por `(stage, desc_index)` ou chave determinística de ordem no `for_each_stage`: `bytes`, `base`, `past_bound_bytes`, `valid`) e **registros únicos** (para `Kind::Record`: `outcome`, `tic`, `tsc`, `unbound`, `unbound_bank`, `unbound_source`, `index`, `base`, `size`). Adicionar novo `LendReason::HandleTableGpuModified` (antes de `HandleTables` ou no lugar quando o motivo é página modificada pela GPU) e seu nome em `LendReasonName`.
  2. Em `vk_graphics_pipeline.cpp` (`CaptureHandles`) e `vk_rasterizer.cpp` (`TryPostDraw`, em E **sem segurar mutex de cache** e antes de `BeginPrepare`):
     - `Kind::CbufArray` (`!buffer_source.enabled && count >= 16`): E valida limites/wrap e `!OverlapsSyncpointShim` (mesmas regras de `cbuf_handles`), lê o bloco com `CbufArrayRead::ReadBlock` para `slot.capture` e segue. Se não couber/overlaps shim, retorna `HandleTables` (empresta).
     - `Kind::Table` (`buffer_source.enabled && count > 0`): E valida `table_base` (`base`, `size`, `IsFullyMappedRange`); consulta sob `buffer_cache.mutex` (somente leitura, sem `DownloadMemory` nem `scheduler`) se algum subsegmento de `[base, base+source.size)` é `IsRegionGpuModified`. **Se limpo:** copia `span` bytes de `gpu_memory` para `slot.capture` e posta. **Se GPU-modified:** retorna `HandleTableGpuModified` (empresta pelo caminho seguro já existente — zero `DownloadMemory` em `TryPostDraw`, zero risco de `PD2-E4-B2`).
     - `Kind::Record` (`index_program != ~0U`): E avalia `index_program` pelos cbufs, lê `base`/`size` da raiz e resolve o registro único sem download; se a faixa do registro está mapeada e **não é GPU-modified** (`IsRegionGpuModified` sob `buffer_cache.mutex`), captura o resultado em `slot.capture` e posta; se for GPU-modified, empresta com `HandleTableGpuModified`.
  3. Em `ConfigureSplitImpl` (`RHalf`, em R): quando `RenderView::active_capture.capture` tem a entrada capturada para `Kind::CbufArray`, `Kind::Table` ou `Kind::Record`:
     - Em `CaptureUse::Read` (`render_thread=on`): R **não chama `download_table` nem lê `gpu_memory`**; consome os bytes/registro direto da captura, alimentando `buffer_texture_handles` e `single_record_handles` normalmente (exclusivos de R) e preservando todos os logs/contadores de elemento excluído/nulo.
     - Em `CaptureUse::Compare` (`render_thread=verify`): R compara os bytes/registro capturados contra a memória/resolução normal e conta qualquer diferença em `handle_diffs` ou ausência em `handle_misses` (ambos têm de ser 0).
- **Dono, thread e lifetime:** `slot.capture` vive em `PostedSlot` (reusado só após `WaitPlayed`); E escreve antes de `Post`, R só lê durante `PlayDraw`. `buffer_texture_handles` e `single_record_handles` do `GraphicsPipeline` são tocados só por R (tanto em `PlayDraw` quanto em `LendDraw`). `buffer_cache.mutex` é tomado em E **antes** de `BeginPrepare` e nunca em R.
- **Não muda:** caminho `render_thread=off` e `lent`; `DownloadMemory` de tabelas modificadas pela GPU (fica no caminho emprestado); invariantes `PD2-E4-B1..B8`.
- **Testes:** novos casos em `src/tests/video_core/render_view.cpp` (captura/leitura/comparação de `CbufArray`, `Table` e `Record`, hit/miss/diff, `HandleTableGpuModified` em `ClassifyKind`/`LendReasonName`) + mutantes correspondentes no script de mutantes de `render_view.h`; `frame-stats-harness` em O2/ASan/TSan; `msvc-check`.
- **Medidas e validação:** Windows Zelda sacada (`render_thread=verify`: `handle_misses == 0`, `handle_diffs == 0`; depois `render_thread=on`: `handle_tables` cai de ~11.500/s para perto de 0, e `HandleTableGpuModified` mostra se há tabelas dinâmicas na GPU).
- **Deixas do revisor:** nenhuma específica; preserva todas as guardas de E4.
- **Pare se:** algum caminho de `ConfigureSplitImpl` para tabela/record precisar de `buffer_cache` em R, ou se `IsRegionGpuModified` em `TryPostDraw` puder disparar `CatchUpRender` sob trava (`PD2-E4-B2`).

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

### 32.10 Rodada Windows `db6007d` (planejador, 2026-11-19; Zelda sacada, 2 partidas, `perf_report.py`)

- **Base** (`20261119-182243_Main_base_db6007d.txt`, janela 58..78 s, 446 quadros, 2923 draws/q): **22,34 FPS** (média 44,8 ms, mediana 44,5 ms, p95 49,8 ms, sd 1,3%), back busy 77,7% (34,8 ms/q), front esperando back 46,5%.
- **Combo `render_thread=on + gpu_thread_placement=pin + guest_counter_read=inline`** (`20261119-182426_Main_custom_db6007d.txt`, janela 54..78 s, 492 quadros): **20,53 FPS** (média 48,7 ms, mediana 48,1 ms, p95 52,8 ms, `>100 ms: 0/min` na janela), subindo +1,26 FPS vs `19e4854` (19,27 FPS).
- **Verificado no log:**
  1. `ResetCounter` postado funcionou: `counter resets posted 53031/s`, `counter reports posted 53783/s`, `draws posted 58149/s`, `run on E for samples room 1108/s`.
  2. **Alarmes de contrato zerados:** `samples drains in a posted packet = 0` (`E5-D5` não disparou), `on E 0`, `on R 0`, `draws off R 0`, `cache lock 0`, `cap 0`, `handle misses 0`, `read ahead 0`; `counter reads 0/s` em todos os cores (`inline` ok).
  3. **Próximo gargalo de `render_thread=on`:** ainda há **`E caught R up by entry: query 26006/s`** (R fica 67,1% ociosa) — os únicos chamadores restantes de `CatchUpSite::Query` são `AccelerateConditionalRendering()` (`vk_rasterizer.cpp:3258`) e `Query` não-samples.
  4. **Alarme real capturado (`third thread = 18` em jogo + shutdown):** `FlushDeferredClear` chamado por `CPUCore_3` (em `OnCPUWrite` durante carga) e `EmuControlThread` (no shutdown) fora de E/R (`texture_cache.h:885, 3270`).
- **Perfil de CPU `db6007dc4f-Ocarina.json` (15,46 s, `on+pin+inline`, `EDEN_BACK_THREAD_STATS=1`; `GPUBack` = 81,2% de 1 núcleo, `GPURender` = 67,5% sendo 48,4% spin em `Loop`):**
  - E descarregou ~30% de trabalho para R, mas devolveu **~32,7% de `GPUBack`** em overhead próprio de `render_thread=on`:
    1. **`Channel<64>::Park` = 22,53% da `GPUBack`:** `AccelerateConditionalRendering` **9,21%** (`Park` 8,23%), `LendDraw` (mesh) **3,74%** (`Park` 3,35%), `ResetCounter` (estouro de `samples_budget`) **3,08%** (`Park` 3,03%), `TryPostQuery` → `BeginPostedPacket` → `WaitPlayed` (anel de 64 cheio) **3,10%** (`Park` 2,99%), `FragmentBarrier` **2,56%** (`Park` 2,48%), `AccelerateInlineToMemory` **2,97%**.
    2. **Empacotamento/cópia por pacote = ~10,2% da `GPUBack`:** `RenderViewState::Fill` + `RenderView::Pack<3584>` (**~5,7%**, rodando até em `EndPostedPacket` de `ResetCounter` e `Query`, 106k/s, e em `CatchUpRender` de `Inline`) + `CaptureHandles` (**4,50%**, incluindo `vector::resize` 1,25%).
  - **Fora de `render_thread=on`:** `BackLoopImpl` self 10,66%, `RtlReleaseSRWLockExclusive` 6,07%, lado buffers em E 22,4%, `FrontRunMacro` alocando heap (`malloc`/`free` ~6,1% da `GPU`), e `CPUCore_0` (94,2%) com 15,2% em `slow reads` de páginas cached não GPU-modified (6,6–9,5M/s).
- **Releitura do perfil e do log (planejador, 2026-11-19; sobre `a131843`):**
  - **Retirada:** "anel `Channel<64>` cheio, subir para 256 zera"; o log dá `full 0/s` e high-water 63–64: a espera é a do slot de payload (`BeginPostedPacket`, `WaitPlayed(number - slots.size())`), e cada slot tem ≥18 KB (`ViewUpdate::words`). Vira experimento medido (128/256), não ganho certo.
  - **Retirada:** "`RtlReleaseSRWLockExclusive` 6,07% é `buffer_cache.mutex`, vale para a base"; 5,58 vêm de `StagingBufferPool::Request` → `_Mtx_unlock`, e o `SharedGuard` só trava com `render_thread=on` (`render_thread.h` `SharedGuard::Lock`): overhead do modo, total ~38% de `GPUBack`.
  - **Retirada:** "`BackLoopImpl` self é custo"; é o E girando à espera do front (`gpu_split.cpp`, 8192 spins; log `back idle 20%`). Com o `Park` 22,5%, ~1/3 da CPU do E é espera.
  - **Retirada:** "`Fill` em Reset/Query é desperdício puro"; `Fill` é delta (`PackAtDraw` limpa `written`): pular só adia os pares; e `PlayOutsideDraw` aplica a view antes do report. "`FragmentBarrier` grava um barrier": chama `RequestOutsideRenderPassOperationContext` (fecha o render pass).
  - **Retirada:** projeção 28–32 FPS; cortar 25% do E inteiro no caminho crítico dá ~25,6 FPS. As esperas não somam: ACR ~2,7 µs por catch-up, `FragmentBarrier` ~15 µs, budget ~22 µs, mesh ~21 µs; com 31,6k catch-ups/s em 165k pacotes/s, tirar um ponto move a espera para o próximo (hipótese). Os 2.604 drains/s do front também expõem o atraso de R.
  - **Fora da conta (medido no perfil):** R está no caminho crítico (~16 ms/quadro): decodificar tabelas 3,3%, `CompactTextureTable::Build` 2,6%, `PushImageDescriptors` 4,8%, cópia dos bytes capturados 1,28% (dupla com `CaptureHandles`), `CounterReportAt` com heap ~1,3%. Sonda: `NoteHandleTableBytes` 1,85% de R só com stats. ACR (`query_cache.h` `AccelerateHostConditionalRendering`) só precisa do cache nos modos condicionais; `True`/`False` ou override ≠ `UseRenderEnable` dispensam catch-up (falta contador por modo). O combo mistura três chaves: os −1,8 FPS não são só do `render_thread`.

### 32.20 Desenho fechado — Lote 1 (`C3-E1`, `C3-E2`, `PD2-E5-M1`, `PD2-E5-B5`, `PD2-E5-D1`) (planejador, 2026-11-19; classe: contrato)

Baseado no acordo fechado em `ConversaDefinitiva.md` (Rodadas 1–4, perfis `382d561` e log `full` `230042`). **5 commits compiláveis independentes** (um por item; Bloco 2 `Front ‖ Back` primeiro, depois Bloco 1 `E ‖ R` e diagnóstico `D1`), zero `if` por jogo, todos num único build Windows.

#### 1. `C3-E1` — Estender `acquire_answer=noted` para `AcquireEqual` (e válvula de poll em `puller.cpp`)

- **Problema (medido):** na base (`382d5611a8-Ocarina-play.json`), `Puller::ProcessSemaphoreTriggerMethod → GpuSplit::Drain → WaitForPosition` é **31,6% de todo o `DmaPusher::DispatchCalls`**. No log `full` (`230042`), `ops equal 376/s, gequal 795/s, mask 0/s` (100% dos não-`GEQUAL` são `AcquireEqual`). No log `382d561`, `acquire_answer=noted` drena **~1.530/s** só por `not gequal` (`~544/s` fresh + `~985/s` polls — `Reason::NotGequal` hoje bypassa a válvula de 1 ms de `OnPoll`, drenando todo poll!).
- **Forma exata:**
  1. Em `src/video_core/engines/acquire_answer.h`:
     - Adicionar `inline constexpr std::uint32_t OpAcquireEqual = 0x1;`, `OpSupported(op)` (`op == OpAcquireGequal || op == OpAcquireEqual`) e `Meets(op, observed, target)` (`op == OpAcquireEqual ? observed == target : observed >= target`).
     - Renomear `Reason::NotGequal` → `Reason::UnsupportedOp` (e texto `"not gequal"` → `"unsupported op"`), atualizar `ReasonBeforeNotes` para testar `!OpSupported(in.op)`.
     - Em `Decide`: usar `Meets(in.op, in.queued.payload, in.value)` em `QueuedKind::Known` e `Meets(in.op, in.published.value, in.value)` em `in.published.found`. Quando não satisfaz, retorna `Answer::NotMet` (no fresh acquire drena como antes; no **poll** cai na válvula de 1 ms de `OnPoll`, cortando os `~985/s` drenos de poll!).
     - `Compare` (`verify`) permanece válido: em `MetByPublished`, `!drained_ready` → `Wrong`; se `drained_ready` em `AcquireEqual`, `drained_word == decision.value`, logo `drained_word < decision.value` é falso (`None`).
  2. Em `src/video_core/engines/puller.cpp`:
     - `static_assert(static_cast<u32>(GpuSemaphoreOperation::AcquireEqual) == AcquireAnswer::OpAcquireEqual);`
     - Linha 173: trocar `op == AA::OpAcquireGequal` por `AA::OpSupported(op)`.
     - Em `VerifyAnswer` (`:211`): imprimir o operador (`==` ou `>=`).
  3. Atualizar descrição de `acquire_answer=noted` em `src/core/policy_registry.h` e `docs/env-switches.md`.
- **Testes e mutantes:** estender `src/tests/video_core/acquire_answer.cpp` (`AcquireEqual` met by queued, met by published, not met em fresh vs poll com válvula fechada/aberta/idle, `verify` `Wrong` quando palavra difere, `AcquireMask` → `UnsupportedOp`) e mutantes correspondentes.

#### 2. `C3-E2` — Anotar releases de inline QMD (`0x107`) no Front (`ReleaseNotes`, base e combo)

- **Problema (medido, Rodada 4 + log `full` `230042`):** `met by a queued release` é **`0/s`** em todas as janelas porque `ReleaseNotes` só é alimentada pelo `puller` (`0/s` releases no Zelda), enquanto os `~1.120/s` de `fresh not met (then drained)` vêm de **`compute QMD` (`283/s`)** e **`compute QMD add` (`461/s`)**. No perfil `382d5611a8-Ocarina-play.json`, **~90% (`0,79 / 0,88`)** das chamadas a `KeplerCompute::ProcessNativeMethod` entram recursivamente via **inline QMD (`method == 0x107`, `kepler_compute.cpp:124-141`)**, cujos **64 words do descritor já estão integralmente em `fs.registers[0xc8..0x107]` na thread Front** — logo não exigem leitura de memória do guest no Front (**`C3-B1` 100% preservado**).
- **Forma exata (fechando `C3-B1`, `C3-B2` e `QMD add` sem relaxação nova):**
  1. Em `src/video_core/native_qmd.h` (puro):
     - `struct InlineQmdRelease { Address destination{}; Word payload{}; bool is_add{}; };`
     - `struct InlineQmdReleases { std::array<InlineQmdRelease, 3> slots{}; std::size_t count{}; bool eligible{}; };`
     - `[[nodiscard]] inline InlineQmdReleases ExtractInlineQmdReleases(std::span<const Word, 64> qmd) noexcept`: verifica `(qmd[18] & 0xff) == 0x30 && !(qmd[4] & 0x100)` (QMD 3.0 válido), `((qmd[4] >> 14) & 0xffff) == 0` (0 dependências), `!(qmd[16] & 1)` (sem QMD dependente encadeado), e valida todos os 3 `ReleaseWords` (`{24, 28, 52}`) com a regra exata de `Signal` (`:93-98`) antes de aceitar. Retorna `eligible = true` e os 0..3 slots habilitados (`flags & (1U << 23)`).
  2. Em `src/video_core/engines/acquire_answer.h` (puro):
     - Adicionar `QueuedKind::KnownAdd` (valor derivado de `PublishedWords` + soma de `QMD add`: só satisfaz `AcquireGequal` sob a mesma hipótese monotônica já declarada para `PublishedWords`; para `AcquireEqual` drena com `Reason::QueuedUnknown`!).
     - Adicionar `ReleaseNotes::NoteAdd(std::uint64_t device_address, std::uint32_t delta, std::uint64_t position, Translation translation, std::uint64_t consumed, PublishedWords::Seen published)`:
       - Se o slot já tem nota em fila (`cell.position > consumed`) para o mesmo `(device_address, translation)` com `Known` ou `KnownAdd` e `cell.payload <= UINT32_MAX - delta`: atualiza `cell.payload += delta` e `cell.position = position` (mantendo o `kind`).
       - Senão, se não há nota em fila para o slot (`cell.kind == None || cell.position <= consumed`) e `published.found` e `published.value <= UINT32_MAX - delta`: grava `{KnownAdd, published.value + delta, position, translation}`.
       - Senão (alinhamento ruim, colisão/evicted, `Unknown`, overflow de `u32`, ou nada publicado): grava `QueuedKind::Unknown` em `position` (garantindo que o acquire drena em vez de ler `PublishedWords` velho!).
     - Em `Decide`: `case QueuedKind::KnownAdd:` se `in.op != OpAcquireGequal` retorna `drain(Reason::QueuedUnknown)`; senão `in.queued.payload >= in.value ? MetByQueued : NotMet`.
  3. Em `src/video_core/memory_manager.{h,cpp}` + `src/video_core/gpu_split.h` + `src/video_core/engines/kepler_compute.{h,cpp}`:
     - `MemoryManager::AddU32AtDevice(DAddr device_addr, u32 delta) -> u32`: lê `memory.Read<u32>(device_addr) + delta`, escreve `memory.Write<u32>(device_addr, value)` e retorna `value` (usado no Back sob `SignalFenceCoalesced`, fechando `C3-B2` para `QMD add` sem segunda tradução; R já está em dia dentro de `SignalFenceCoalesced`).
     - `GpuSplit::NoteReleaseAdd(u64 device_address, u32 delta, Translation translation)` delegando a `release_notes->NoteAdd(..., write_position, translation, ConsumedNow(), SessionPublishedWords().At(device_address))`.
     - Em `KeplerCompute::FrontState`: registrar endereços que receberam `action == 12` (`method == 0xb0 && (argument & 15) == 12`) em `std::unordered_set<GPUVAddr> deferred_dep_addresses` (limpo em `LeaveFront()`).
     - Em `KeplerCompute::FrontCallMultiMethod`: quando `method == 0x107 && split.ReleaseNotes() != nullptr`, despachar cada palavra via `FrontCallMethod` (caminho único para `0x107`).
     - Em `KeplerCompute::FrontSendInlineQmd` (chamado em `FrontCallMethod` e `FrontRunMacro::emit` quando `method == 0x107` e `split.ReleaseNotes() != nullptr`):
       - Confere a condição de lançamento de `kepler_compute.cpp:135` (`(fs.registers[0xa7] & (1U << 24)) || !(fs.registers[0xcc] & (1U << 12))`), `qmd_dest = ((u64{fs.registers[0xc6]} << 32) | fs.registers[0xc7]) << 8`, `!fs.deferred_dep_addresses.contains(qmd_dest)`, e chama `ExtractInlineQmdReleases(fs.registers[0xc8..0x107])`.
       - Lê `before = memory_manager.CommandMapGeneration()`, checa `memory_manager.IsFullyMappedRange(qmd_dest, 256)`, traduz cada slot habilitado (`(dest & 3) == 0`, `GpuToCpuAddress`, `!SessionGpuWrittenPages().Test(dev)`), faz acquire fence e confirma `GuardStable(before, after)`.
       - Se todos os slots traduzirem de forma estável: envia `split.Defer([this, bound_targets] { next_inline_qmd_targets = bound_targets; })` **imediatamente antes** de `split.Method`/`split.MacroWrite` para `0x107` (preservando `SelectEngine`, `NoteOtherEngineEntry`, `LastComputeEntry`, `macro_md` e `ClearNativeFailures`), e logo após o commit anota cada slot em `split.NoteRelease` (`!is_add`) ou `split.NoteReleaseAdd` (`is_add`).
       - No Back (`ProcessNativeMethod`, topo do `if (method == 0x107)`): consome `const auto bound_targets = std::exchange(next_inline_qmd_targets, {});` (nunca vaza se `0x107` falhar) e passa `bound_targets` ao callback de release de `scheduler.Signal`: para `!is_add`, `AcquireAnswer::Publish(target, QueryAtDevice, Query)`; para `is_add` com `target.bound`, `SignalFenceCoalesced` chama `memory_manager.AddU32AtDevice(target.device, payload)` e `AA::PublishLanded(target.device, value)`.
       - QMDs não-inline (`0xaf`/`0xb0`) ficam fora (zero leitura de memória do guest no Front; `C3-B1` intacto).
- **Testes e mutantes:** casos puros de `ExtractInlineQmdReleases` (QMD válido, versão/queue inválida, `deps > 0`, encadeado, formato de release inválido, múltiplos slots) e de `ReleaseNotes::NoteAdd` + `Decide(KnownAdd)` (`AcquireGequal` met/not-met, `AcquireEqual` → drain `QueuedUnknown`, encadeamento `Known → KnownAdd`, overflow de `u32`, sem `published` → `Unknown`, `verify` `Unlanded`) em `src/tests/video_core/acquire_answer.cpp` + mutantes.

#### 3. `PD2-E5-M1` — `macro_query_reads=exact|stale` + `MarkRenderTarget` (passo 4 do laço `E ‖ R`)

- **Problema (medido):** sob `render_thread=on` + `macro_on_back=on`, `ReadMacroMemory` (`maxwell_3d.cpp:371`) chama `memory_manager.ReadBlock` → `FlushRegion(All)` **18,4k/s** (6 palavras/leitura), disparando **17,4k–24,2k/s** de `CatchUpRender(MemoryFlush)` (`12,4%` de E, `10,3%` só de `Park` = ~3,7 ms/quadro). Pular só `CatchUpRender` migraria a espera para `ReleaseFences` dentro de `query_cache.FlushRegion` (`ConversaDefinitiva.md`, Rodada 2 do revisor).
- **Política (relaxado declarado, `AGENTS.md` 4):** `macro_query_reads=exact|stale` (L4, limite de processo, padrão **`exact`** até conferência de imagem no Windows; sem alias), registrada em `src/core/policy_registry.h` e `docs/env-switches.md` no mesmo commit. `stale` só atua quando `render_thread=on`; com outro modo de `render_thread`, o construtor do rasterizador loga claramente que `macro_query_reads=stale` ficou inativo (nada falha em silêncio).
- **Escopo do chamador (`src/video_core/render_view.h` + `src/video_core/engines/maxwell_3d.cpp:371`):**
  - `class MacroQueryReadScope` (RAII `thread_local bool`, salva/restaura o valor anterior, não-copiável) + `[[nodiscard]] static bool Active() noexcept`.
  - Armado em torno de `memory_manager.ReadBlock(...)` dentro de `Maxwell3D::ReadMacroMemory`. Nenhuma outra chamada a `FlushRegion` (leituras de CPU, shader cache, etc.) é afetada.
- **Marca de render targets em E (`src/video_core/render_pages.h` + `src/video_core/renderer_vulkan/vk_rasterizer.cpp`):**
  - `RenderPages::Marks` ganha `render_target_words(pages / 64 + 1)` (sticky, 4 KiB, igual a `pool_words`/`query_words`), `MarkRenderTarget(address, size)` e `AnyRenderTarget(address, size)`.
  - Em `PostedDraws`: `NoteRenderTargets(Tegra::MemoryManager& memory, const Maxwell& regs, bool rt_dirty)` chamado em `TryPostDraw` e `TryPostClear` **antes** de `render_view->Fill(...)` limpar `r_only_bits` (`rt_dirty = maxwell3d->dirty.flags[VideoCommon::Dirty::RenderTargets]`).
  - **Caminho rápido por draw:** se `!rt_dirty && rt_marked_memory == &memory && rt_marked_generation == generation && !rt_marking_uncertain`, retorna imediatamente (0 trabalho).
  - **Marcação:** lê `before = memory.CommandMapGeneration()`; percorre color RTs ativos (`i < min(regs.rt_control.count, NumRenderTargets)`, `Address() != 0`, `format != NONE`) via `ImageInfo(regs.rt[i], regs.anti_alias_samples_mode)` + `CalculateGuestSizeInBytes(info)` e zeta ativo (`regs.zeta_enable && regs.zeta.Address() != 0`) via `ImageInfo(regs.zeta, regs.zeta_size, regs.anti_alias_samples_mode)` + `CalculateGuestSizeInBytes(info)`; traduz página a página (`DEVICE_PAGESIZE`) com `memory.GpuToCpuAddress` e chama `marks.MarkRenderTarget`. Lê `after = memory.CommandMapGeneration()` após acquire fence (`RenderPages::GuardStable(before, after)`).
  - **Incerteza conservadora:** se qualquer página de um RT/zeta ativo não traduzir ou `!GuardStable(before, after)`, marca `rt_marking_uncertain = true` (não atualiza `rt_marked_generation`). `rt_marking_uncertain` só zera em `CatchUpRender` (com R em dia, sem draws/clears postados pendentes). Em startup e `BindChannel`, `rt_marked_memory = nullptr` força marcação no próximo post.
- **Regra pura (`src/video_core/render_view.h`):**
  - `enum class MacroQueryReadVerdict : std::uint8_t { CatchUp, StaleHit };`
  - `struct MacroQueryReadInputs { bool render_thread_on{}, stale_policy{}, in_macro_read{}, on_lender{}, lists_fed{}, rt_marking_uncertain{}, any_query{}, any_image{}, any_pool{}, any_render_target{}, any_buffer_gpu_written{}; };`
  - `[[nodiscard]] constexpr MacroQueryReadVerdict DecideMacroQueryRead(const MacroQueryReadInputs& in) noexcept`: retorna `StaleHit` sse `render_thread_on && stale_policy && in_macro_read && on_lender && lists_fed && !rt_marking_uncertain && any_query && !any_image && !any_pool && !any_render_target && !any_buffer_gpu_written`; senão `CatchUp`.
- **Aplicação (`vk_rasterizer.cpp:2567`, `FlushRegion`):**
  - Antes de `CatchUpRender(MemoryFlush)`: se `addr != 0 && size != 0` e `render_thread_on && macro_query_reads_stale && RV::MacroQueryReadScope::Active() && render_thread->OnLender()`, testa `any_buffer_gpu_written` página a página em `SessionGpuWrittenPages()` (só confiado com `lists_fed = Core::Policy::Session().gpu_written_lists_cut`), `marks.AnyQuery/AnyImage/AnyPool/AnyRenderTarget`, e chama `DecideMacroQueryRead`.
  - Se `StaleHit`: incrementa `RV::checks.macro_query_reads_stale` (impresso na linha `Render thread`) e **retorna imediatamente** (sem `CatchUpRender`, sem `DownloadMemory` e sem `query_cache.FlushRegion` / `ReleaseFences`). Se `CatchUp`: segue o fluxo exato existente.
- **Testes e mutantes:** casos puros de `DecideMacroQueryRead` (cada um dos 11 campos), `MacroQueryReadScope` (aninhamento e exceção), `Marks::MarkRenderTarget`/`AnyRenderTarget` em `src/tests/video_core/render_view.cpp`; política em `policy-harness`; mutantes em `render-view-mutants.py`.

#### 4. `PD2-E5-B5` — `FragmentBarrier` postado como `PacketKind` (e `TiledCacheBarrier` no-op sem catch-up)

- **Problema (medido):** `E caught R up by entry: other` é **~1.287–1.400/s** (`FragmentBarrier` ~0,8 ms/quadro de `Park`), e `FragmentBarrier()` (`vk_rasterizer.cpp:3205`) só chama `scheduler.RequestOutsideRenderPassOperationContext()`. `TiledCacheBarrier()` (`:3211`) tem corpo vazio (`TODO`), mas chama `CatchUpRender(Other)`.
- **Forma exata:**
  1. Em `src/video_core/render_view.h`: adicionar `FragmentBarrier` em `enum class PacketKind` e `posted_fragment_barriers` em `CheckSnapshot`/`CheckCounters`/`FormatPosting`.
  2. Em `src/video_core/renderer_vulkan/vk_rasterizer.cpp`:
     - `TryPostFragmentBarrier()`: `BeginPostedPacket()`, `slot->kind = PacketKind::FragmentBarrier`, `EndPostedPacket(*slot)`, conta `posted_fragment_barriers`. Não toca `samples_budget`.
     - `FragmentBarrier()`: se `render_thread_on && TryPostFragmentBarrier()`, retorna; senão `CatchUpRender(Other)` + `scheduler.RequestOutsideRenderPassOperationContext()`.
     - `PlayOutsideDraw`: `case PacketKind::FragmentBarrier: scheduler.RequestOutsideRenderPassOperationContext(); break;`.
     - `TiledCacheBarrier()`: remover o `CatchUpRender(Other)` (corpo é no-op declarado).
- **Testes e mutantes:** atualizar contagem/formatação de `FormatPosting` em `src/tests/video_core/render_view.cpp` + mutante em `render-view-mutants.py`.

#### 5. `PD2-E5-D1` — Diagnóstico barato sob `BackStats::Enabled()` (tempo dormido por site + contador `OCCL_LEAN`)

- **Objetivo (acordo `ConversaDefinitiva.md` Rodada 3):** dar dono aos ~8,4–9,3 ms/quadro em que E fica off-CPU (`Park` vs `BackLoop` vs `Finish`) e medir quantos draws do Zelda cumprem a condição de `OCCL_LEAN` antes de desenhar o Bloco 3. **Custo com stats desligado:** zero em `Park` (`clock == nullptr`), zero no `BackLoop` (`idle_start == 0`), e um teste de `BackStats::Enabled()` por draw.
- **Forma exata:**
  1. **Tempo dormido de E:**
     - `render_thread.h`: `Channel::Park(number)` retorna `std::uint64_t` (ticks gastos dentro de `e_wake.wait` quando `clock != nullptr`, senão `0`) e soma em `counters.e_sleep_ticks`. `WaitPlayed(number)` devolve esse valor. `FormatLine` imprime `E slept X/s (Y.Y ms/s)`.
     - `render_view.h` + `vk_rasterizer.cpp`: `CheckCounters`/`CheckSnapshot` adicionam `catch_up_sleep_ticks[CatchUpSite::Count]` e `slot_wait_sleep_ticks`, somados em `CatchUpRender` e `BeginPostedPacket` só quando o retorno de `WaitPlayed` é `!= 0`; `FormatPosting` imprime `E park sleep by site (ms/s): ...` (só sites > 0).
     - `gpu_split.cpp:659` + `back_thread_stats.{h,cpp}`: ao redor de `wake.wait(seen, seq_cst)` sob `if (idle_start != 0)`, acumular `draw_thread.back_sleep_ticks` e imprimir ms/s junto a `back slept`.
  2. **Contador `OCCL_LEAN`:**
     - `vk_graphics_pipeline.{h,cpp}`: pré-calcular `bool fragment_occl_lean_eligible` no construtor (`infos[NUM_STAGES - 1] != nullptr` e no fragment `Shader::Info`: `!uses_demote_to_helper_invocation && !stores_frag_depth && !stores_sample_mask && !uses_global_memory && storage_buffers_descriptors.empty() && image_descriptors.empty() && image_buffer_descriptors.empty()`), exposto por `IsFragmentOcclLeanEligible()`.
     - Regra pura `IsOcclLeanDraw(bool fragment_eligible, bool alpha_to_coverage, bool alpha_test, bool color_mask_common, u32 rt_count, const std::array<bool, 8>& rt_active, const std::array<std::uint8_t, 8>& color_masks)` em `src/video_core/render_view.h`.
     - Contado em `RasterizerVulkan::Draw` (base e `render_thread=on`) somente quando `BackStats::Enabled()`, impresso na linha `Draw ends` (`occl-lean candidates X/s`).
- **Testes e mutantes:** casos puros de `IsOcclLeanDraw` (todos os campos) em `render_view.cpp` e de `e_sleep_ticks` em `render_thread.cpp` + mutantes.

#### Critério de pronto do Lote 1 no Windows
- **Base (`policies: default`, sem stats + 1 partida com `acquire_answer=verify`):** drains do `Front` caindo de **~2.794/s → < 1.000/s**, espera do `Front` `< 20%` (hoje 46%), `met by a queued release > 0/s`, `verify` (`Unlanded` = 0, `Wrong` = 0), imagem idêntica, salto real de FPS já na base.
- **Combo (`render_thread=on, gpu_thread_placement=pin, guest_counter_read=inline, macro_query_reads=stale`):** drains do `Front` `< 1.000/s`, `memory flush + ReleaseFences < 3k/s` (sem migração), `Park` total de E `< 12%` (hoje 22,1%), imagem idêntica ao `exact`, FPS ≥ base.
- **Decisão destravada para o Bloco 3:** contagem real de `occl-lean candidates/s` e repartição dos ms dormidos em `Park` vs `BackLoop` vs `Finish`.

### 32.22 Fechamento dos deltas `C3-E1-B1` e `PD2-E5-M1-B1` (planejador, 2026-11-19; sobre `13a7230b`)

Só os dois `[B]` de 32.21 (vale este texto sobre os pontos correspondentes de 32.20 itens 1 e 3):

1. **`C3-E1-B1` (fechado):** em `AcquireAnswer::Decide` (`src/video_core/engines/acquire_answer.h`):
   - `QueuedKind::Known`: continua usando `Meets(in.op, in.queued.payload, in.value)` para `AcquireGequal` e `AcquireEqual` (`MetByQueued`, ordenado pelo Back na fila como o hardware).
   - `in.published.found` (sem nota em fila): **somente `OpAcquireGequal`** pode retornar `Answer::MetByPublished`. Para **`OpAcquireEqual`**, qualquer `in.published.found` (inclusive quando `in.published.value == in.value`, onde a CPU do guest pode ter zerado a palavra depois da publicação) retorna **`Answer::NotMet`** — no fresh acquire drena e lê a memória; no **poll** cai na válvula de 1 ms de `OnPoll` (em vez de drenar todo poll).
   - **Teste e mutante obrigatórios (`src/tests/video_core/acquire_answer.cpp`):** caso explícito `AcquireEqual` com `published.found == true && published.value == in.value` comprovando `Answer::NotMet` (fresh drena; poll com válvula fechada retorna `PollStep::Wait`, válvula aberta/idle retorna `PollStep::Drain`), com mutante que derruba qualquer retorno `MetByPublished` em `AcquireEqual`.
2. **`PD2-E5-M1-B1` (fechado):**
   - **Portão pela política:** `NoteRenderTargets` **só** roda em `TryPostDraw` e `TryPostClear` quando `macro_query_reads_stale` está ativo (com o padrão `exact`, zero chamadas e zero custo no caminho por draw).
   - **Tradução por faixa contígua:** em vez de iterar página a página de 4 KiB, `NoteRenderTargets` chama `memory.GetSubmappedRange(gpu_addr, guest_size)` (`src/video_core/memory_manager.cpp:901`, que já percorre `big_page_table_dev` e agrupa em segmentos contíguos de `DAddr`). Para cada segmento `(seg_gpu, seg_size)`, faz **uma** chamada `memory.GpuToCpuAddress(seg_gpu)` e chama `marks.MarkRenderTarget(*dev, seg_size)` (bits de 4 KiB em memória, sem tocar a tabela de páginas). Se `seg_gpu != expected || seg_size == 0 || !dev`, ou ao fim `expected != gpu_addr + guest_size`, ou `!GuardStable(before, after)`, marca `rt_marking_uncertain = true`.
   - **Diagnóstico (só com `BackStats::Enabled()`):** `CheckCounters`/`CheckSnapshot` adicionam `rt_mark_calls` e `rt_mark_segments` (contando execuções de marcação e segmentos traduzidos), impressos na linha `Render thread` quando `macro_query_reads=stale`.
3. **`[D]` de 32.21 decididos:** `C3-E1-D1` (aceito: `poll_waits`/`poll_valve`/`poll_idle` já saem na linha `Acquire answer`, e o codador acrescenta a separação `equal` vs `gequal` nos 3 contadores de poll ou no relato); `C3-E2-D1`/`D2` (declarar a suposição monotônica de `KnownAdd` em `policy_registry.h` e `env-switches.md`, e relatar `Unlanded` do `verify`); `M1-D2` (coberto pelo contador `macro_query_reads_stale`).

### 32.24 Relato: Lote 1 completo (codador, 2026-11-20; `367c74af..954f3059`)

```text
Item: Lote 1 (C3-E1, C3-E2, PD2-E5-M1, PD2-E5-B5, PD2-E5-D1). Commits: `367c74af..954f3059` (5 commits). Relato: `draw-path-plan.md` 32.24.
Harnesses: frame-stats-harness: 432 casos / 655097 asserções, O2 + TSan + ASan/UBSan; policy-harness: 106 casos (+1), O2 + ASan; qmd-harness: 14 casos, O2 + ASan, 3 ordens; back-stats-harness: 36 casos.
Mutações: acquire-answer 99 de 99; qmd (Extract) 12 de 12 novas; render-view mq/b5/d1o 29 de 29; render-pages 21 de 21; render-thread d1 6 de 6; policy mqr 6 de 6; controle 0 de N.
msvc-check: 15 arquivos, 13 checados, 2 não checados (vk_rasterizer.{cpp,h}: libavcodec), 0 achados.
Não compilou na nuvem: vk_rasterizer.{cpp,h}, vk_graphics_pipeline.{h,cpp}, memory_manager.cpp, gpu_split.cpp, back_thread_stats.cpp, kepler_compute.cpp (só sintaxe pelo msvc-check onde marcou checado), puller.cpp.
Só o Windows confirma: tudo do front/back (drains, `Unlanded`, `Wrong`), a imagem do `macro_query_reads=stale`, a linha `Render thread` e os contadores novos.
Custo esperado: C3-E1/E2 só no front por acquire e por escrita 0x107 (sem memória do guest); M1 zero no padrão `exact` (um teste de bool em FlushRegion); B5 troca catch-up por post; D1 só sob BackStats::Enabled().
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- Desvio de M1 (`NoteRenderTargets`): compara as palavras dos registradores de RT (`RenderTargetKey`) em vez do dirty flag `RenderTargets`, porque o `Fill` de qualquer pacote postado e um draw emprestado consomem o flag sem marcar; chamado em `TryPostDraw` e `TryPostClear`.
- C3-E2: `deferred_dep_addresses` registra ação 12 **e 7** (também por `0xaf`), apaga ao carregar o QMD inline, e inclui o alvo de cadeia (`qmd[15]`) de QMD inline encadeado; só `registers[0xc6]` ≠ 0 torna o QMD inelegível. Notas só com todos os slots traduzidos, sem shim de syncpoint, sem página GPU-written, geração estável. `AddU32AtDevice` não chama o guarda E4d; o lambda chama `NoteStreamWrite` com o endereço de GPU antes.
- D1: `IsOcclLeanDraw` não tinha regra no desenho; decidi: fragmento elegível, sem alpha-to-coverage nem alpha test, e nenhum alvo ativo com máscara de cor (máscara comum → a do alvo 0). Draw emprestado a R não é contado. `WaitPlayed` mantém `bool`; `WaitPlayedSlept` devolve os ticks. Produtor do acquire drenado: só o último **publicado** (nota na fila não guarda produtor).
- Deixas: (a) ação 7/12 vinda de outro canal do mesmo espaço de endereços, ou decremento por cadeia de QMD não-inline, não é vista pelo front; (b) QMD inline anotado que falha (`QMD history limit`, erro) resume o acquire sem o release: aparece como `Unlanded` no `verify`; (c) `KnownAdd` assume valor monotônico (declarado em `policy_registry.h`).
- Mutantes `render-view-mutants.py`: `block-bytes-kept` já falhava antes (padrão velho desde `127f9160`, H1); rodei só os novos por nome. Equivalentes deixados: `d1-sleep-overwrites` (um sono por espera) e `d1o-count-unclamped` (acesso fora do array, não asserção).

### 32.25 Parecer do diff do Lote 1 (`367c74af..954f3059`) (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Vai ao Windows; a decisão de 32.23 sobre medir o front antes de M1/B5 é
do usuário, e os cinco commits são independentes.

- **[D] C3-E2-D3 (premissa, segue de 32.23):** o diff entrega o contador `drained_producer` por acquire drenado, mas
  só com o último produtor **publicado** (nota na fila não guarda produtor, relato 32.24). Um acquire que espera um
  QMD inline ainda não executado aparece como o produtor do valor velho. Para provar que os ~1.120/s `not met` eram
  QMD inline, compare `drained_producer` com `met by a queued release` na mesma janela, antes e depois.
- **[D] C3-E2-D4:** `AddU32AtDevice` escreve no endereço de dispositivo que o front ligou, mas avisa a guarda E4d com o
  endereço de GPU (`kepler_compute.cpp`, lambda do `QMD add`). Num remapeamento entre o front e o back, a guarda vê a
  página nova e a escrita cai na antiga. É o mesmo cenário que o C3-B2 já trata para o release; vale um teste ou uma nota.
- **[D] C3-E2-D5 (deixa declarada, risco no lado errado):** PCAS (ações 7/12) de outro canal no mesmo espaço de
  endereços não é visto pelo front; um QMD inline que herde essas dependências não roda na hora, e o acquire resumido
  pela nota passa antes do release. O `verify` conta como `Unlanded`; a partida com `acquire_answer=verify` do critério
  de pronto precisa sair com `Unlanded` = 0.
- **[D] M1-D3:** com `stale`, os resultados de reports já executados cujas fences completaram só aterrissam no próximo
  `ReleaseFences` de outro caminho (é o relaxado declarado). Conferir na partida de imagem se algum objeto pisca.
- **[D] Ferramenta:** o mutante `block-bytes-kept` de `render-view-mutants.py` não aplica desde `127f9160` (H1 mudou o
  código e o padrão não acompanhou); hoje ele não mede nada. Atualizar o padrão.
- **Fora do diff:** nada.

Conferido, com `arquivo:linha`:
- **C3-E1:** `Meets` no `Known`; publicado em `AcquireEqual` → `NotMet`; `KnownAdd` drena no `EQUAL`.
- **Release do `QMD add`:** aterrissa na hora sob as fences não atrasadas (`fence_manager.h:84-95`, mesma condição de
  `ReleasesLandAtOnce`, `puller.cpp:152-157`).
- **Extração do QMD inline:** a regra de formato é idêntica à do `Signal` (`native_qmd.h:95-100`); a herança de
  dependências diferidas segue o `action 3` (`:72-73`); o endereço do QMD exclui `0xc6 != 0`, que o back trunca ao
  gravar `0xad` (`kepler_compute.cpp:124-141`); o registrador `0x107` é gravado por `FrontApply` antes do `Prepare`.
- **M1:** o teste `stale` vem antes do `CatchUpRender` no `FlushRegion` e só roda com a política ligada; o escopo é armado
  só em `ReadMacroMemory`; o `rt_marking_uncertain` é zerado dentro de `if (render_thread_on)` no `CatchUpRender`; a
  marcação compara as palavras dos registradores e só roda com `stale`.
- **D1:** a contagem do draw postado fica atrás de `BackStats::Enabled()`, sem contar duas vezes (o postado sai antes do
  `PrepareDraw`, e o emprestado roda em R e não conta).

**Rodou:** leitura do diff. **Não rodou:** harness, mutantes, `msvc-check` (relatados em 32.24 com contagem, sem
divergência); compilação dos `vk_*`, `kepler_compute.cpp`, `puller.cpp` e `memory_manager.cpp` no MSVC; Windows.

### 32.26 [B] tardio do Lote 1: a base trava no boot (revisor, 2026-11-20; build `ff922671`)

- **[B] Lote1-B1 (tardio, medido no Windows):** com as políticas padrão (`play`), o Ocarina para aos ~21 s
  (`20261120-083003_Main_play_ff92267.txt`). Os canais 2 e 3 suspendem em `0x2913ed1000` pedindo 2 (atual 1) às 20,67 s
  e nunca resumem; o canal 1 resume em `0x290d675000 == 1` às 20,71 s, suspende de novo às 21,35 s com a palavra de
  volta a 0 e nunca resume; depois disso não há mais apresentação. No `382d561` (`20261119-225349_Pai_play`), as mesmas
  esperas resumiam em ~3–16 ms. Assinatura: um release que deveria aterrissar não aterrissa (ou aterrissa em outra
  palavra). Só C3-E1 e C3-E2 mudam o caminho padrão; M1 e B5 só agem com `render_thread=on`, e D1 só com stats.
  A leitura do diff não achou a linha (o despacho por palavra da `0x107` no front e no back é equivalente; o acquire
  fresco com `NotMet` drena e lê como antes; `AA::Publish` e `AddU32AtDevice` repetem o caminho antigo no endereço
  ligado). Fecha quando: a causa estiver isolada e corrigida, e a partida `play` passar da sacada com `verify` sem
  `Wrong`/`Unlanded`.
- **Isolamento pedido ao usuário (sem rebuild):** `play; EDEN_POLICY=acquire_answer=drain` (sem tabela de releases:
  desliga C3-E1 e C3-E2) e `base; EDEN_POLICY=acquire_answer=verify` (decide pelas regras novas, mas drena e confere;
  roda o release ligado do C3-E2 no back). Se o primeiro roda e o segundo trava, a causa está no release ligado do back
  (C3-E2); se os dois rodam, está numa decisão que resume cedo, e o `verify` mostra a palavra.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.

