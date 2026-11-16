# Caminho do draw: plano

Plano do trabalho grande de desempenho na thread de trás: o draw guardado, as escritas de registrador em bloco e os
custos fixos por draw. A ordem entre este e os outros itens está em `plan.md`; a medida que o motiva, em
`speed-round.md` V10.1 a V10.6. Estado: **rascunho para o usuário e para o revisor**; nada daqui foi ao codador além
da medida (DP0). Revisão arquitetural de 2026-11-14: separação de responsabilidades, Regra da Dependência e camadas
concêntricas (3.1 a 3.3). São requisitos propostos para o desenho fechado; não há ganho nem integração demonstrados.
As versões anteriores das seções 2 a 7, 9 e 10 estão em `history/draw-path-plan-record.md`.

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| DP0 | medida: contadores do caminho do draw e simulação das formas de guardar | `encerrado`: rodada e recorte por tabela lidos (7.3) | 7.3 |
| DP1 | geração por slot nos caches (view, imagem, sampler, buffer) | `em desenho` | 4.2, 7 |
| DP2 | draw guardado, seção de texturas | `em desenho`, adiado: o recorte por tabela só passa o portão no Ocarina (7.3) | 4, 7.3 |
| DP3 | draw guardado, seções de storage e de buffers | `em desenho`; espera DP2 no Windows | 4.4, 7 |
| DP4 | uniformes: cópia de bytes iguais pulada; tradução do endereço | `aberto`; espera DP0 | 6, 7 |
| DP5 | escritas de macro em bloco | `em desenho` (pré-desenho em `ocarina-walk-design.md` 5); espera DP0 | 5, 7 |
| DP6 | custos fixos por draw (filtro do `FlushCaching`, chave do pipeline, LRU) | `aberto`; espera DP0 | 6, 7 |
| E2a | escritas do jogo: a resposta "segurada" sem a trava dos caches | medido no FE (15): ~10% sem estatísticas; padrão `mirror` no `dev` (`35d99b41`); A/B e revisão em lote devidos | 11, 15 |
| DT | arrays de tabela de textura em descriptor set próprio, guardado por array | `em desenho` (rascunho para o revisor) | 12 |
| GW | medida: esperas de GPU fora da trás por origem | `encerrado`: são fences da frente (15) | 13, 15 |
| MD | leituras de memória de macro sem o dreno (desenho próprio) | `verify` com 0 diferenças e 91% de acerto (15); fotos pela id do espaço e `snapshot` como padrão no `dev` (`0d049108`, `04e443db`; 14.4, 14.5); falta o FPS sem estatísticas no Windows; revisão em lote devida | 14, 14.4, 14.5, 15 |
| ED | declaração do que cada entrada do anel escreve, como tabela única para MD, UM e barreiras | `aberto`; primeira versão: a tabela do relato de MD-0 (registro, 14.2) e as classes de 14 | 3.4 |
| FA | arena por quadro para os temporários por draw da trás | `aberto`; localizada, depois dos protótipos | 3.4 |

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

### 3.4 Os princípios do texto aplicados aos itens de agora (planejador, 2026-11-15; pedido do usuário)

O emulador não escolhe a cena nem a ordem: o jogo manda os comandos. Cada princípio entra onde muda custo ou risco
medido, e a tabela diz também onde **não** entra.

| Princípio | Onde entra | O que fica de fora, e por quê |
| --- | --- | --- |
| Dados contíguos (DOD) | tabelas de tamanho fixo e mapeamento direto no que roda por draw ou por escrita: escritas anotadas e fotos de MD, espelho de E2a, palavras de descritor por array em DT, blocos importados de UM como (índice, offset) | um ECS geral: não há entidades para compor, o estado é o do hardware emulado |
| Alocadores próprios | **FA (item novo):** arena por quadro para os temporários por draw da trás (o perfil mostra ~2% da trás no alocador do sistema no Ocarina e ~1% zerando vetores no FE); pool por pipeline para os sets de DT | trocar o alocador global |
| Tarefas em paralelo | compilação de shaders e decodificação de texturas, que já são tarefas; preparar draws em paralelo só depois que o draw for um pacote imutável e a trás voltar a ser o limite | paralelizar a aplicação de comandos: a ordem é do hardware |
| Handles com geração | blocos importados de UM e sets guardados de DT referidos por índice e geração; os caches continuam donos (DP1 quando um consumidor precisar) | geração em todo slot agora: custa em todos os caminhos sem consumidor que a use |
| Fronteira imutável entre simulação e renderização | a frente é a simulação do processador de comandos, a trás é a renderização: o anel é o instantâneo. MD formaliza o que a frente pode ler (só o que é dela e o que a trás publica sem trava); a regra "a frente não consulta caches" é esse princípio | triple buffering de quadro: o jogo já controla o seu |
| Contratos conferíveis | os modos `verify` de E2a e de MD e as conferências de UM-2 rodam só quando pedidos; `ASSERT` de desenvolvimento nos invariantes novos | — |
| Grafo declarativo de leituras e escritas | **ED (item novo): toda entrada do anel declara o que escreve** (faixa conhecida, sem faixa, só cache, nada). A tabela de 14.2 é a primeira versão; MD decide dreno por ela, UM decide o que precisa de cópia por ela, e as barreiras do Vulkan passam a sair dela em vez de serem postas à mão por caminho | reordenar passes: a ordem dos comandos é exata (3.3) |
| Passo de tempo fixo | — | não se aplica: o tempo é do jogo; a apresentação já é desacoplada |
| Degradação com fallback | caminho de cópia de hoje quando o import de UM falha ou a faixa não é elegível; view nula tipada; draw recusado com contador | falha silenciosa: toda queda para o fallback é contada (`AGENTS.md` 5.1) |
| Orientado a dados | escolhas na L4 (`EDEN_POLICY`) e perfis por título como dado; classes de entrada de ED como tabela, não como `if` espalhado | — |
| Sistemas sem estado | núcleo puro com o estado entregue por parâmetro e testado sem backend (`macro_read_sim.h`, `held_write_answer.h`, `draw_path_stats.h`): é a forma de todo item novo | recarga de módulo em execução |
| RHI enxuta | o que é do Vulkan fica no adaptador (3.1, 3.2): handles, pools, import de memória; o núcleo fala em faixas e índices | um segundo backend novo |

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

### 7.5 Revisão geral depois dos perfis (planejador, 2026-11-15; mesmas partidas e perfis de 7.4)

**A conta da cadeia (medido nas partidas com estatísticas; sem elas os valores absolutos caem, a forma não).**

| Por quadro | FE, praça (47,2 ms) | Ocarina, sacada com `cut` (54,6 ms) |
| --- | --- | --- |
| frente: trabalho próprio | 11,8 ms | 22,2 ms |
| frente esperando a trás (drenos) | 27,9 ms (40 drenos de `semaphore acquire`) | 32,4 ms (~1.450 drenos; ~1.250 de `macro memory`) |
| frente esperando o jogo | **7,4 ms** | 0 |
| trás ocupada / ociosa | 39,8 / 7,4 ms | 41,4 / 13,2 ms |

- **FE:** a trás só fica ociosa quando a frente espera o jogo. O teto de E2a é esse atraso do jogo (7,4 ms com
  estatísticas; hipótese de que a causa é a trava, a decidir pela linha por núcleo de 11.2).
- **Ocarina:** o jogo está sempre adiantado. A trás fica ociosa 13,2 ms por quadro **enquanto a frente trabalha
  sozinha**: frente e trás se alternam, e o trabalho da frente entra no quadro quase 1 para 1, como
  `perf-ledger.md` 8.5 já dizia. Sem estatísticas a frente trabalha ~12,6 ms por quadro e a trás gira ociosa ~6,6 ms.
  E2a não ajuda aqui.

**Onde a trás gasta, sem estatísticas (perfis; % das amostras da thread, soma de nós da árvore):**
- **O complexo "uniforme por comando"** no Ocarina: ~23% da trás (~17% do tempo de parede, ~8 ms por quadro). O jogo
  escreve ~7,5 palavras de uniforme por draw por comando (`cb_data`, 400 mil/s; FE 528 mil/s). Cada draw paga: as
  escritas na memória do jogo (`WriteBlockCached`), um lote de `FlushCaching` com duas travas, a cópia de ~16 KB de
  uniformes (`BindHostStageBuffers`), a sincronização dos buffers que cobrem as mesmas páginas e a troca de proteção
  de página (`HostMemory::Protect` na trás, 1,3%), mais os uploads inline (`AccelerateInlineToMemory`, 6,8%).
- **Tabelas de textura no FE:** cada draw com tabela (6,9 mil/s) liga ~2.950 elementos em ~2,9 arrays. Os descritores
  já são reaproveitados em 83% dos arrays, mas vão no mesmo descriptor set dos uniformes, que mudam a cada draw:
  `sets kept 0/s`. Custo por draw com tabela: ~70 KB copiados para a fila, ~70 KB guardados para comparar e o driver
  reescrevendo o set inteiro no worker (26% de um núcleo, quase todo num laço do driver). Na trás: `memcpy` de
  `PushImageDescriptors` 5,1%, de `ConfigureDraw` 2,4%, `memcmp` ~1%: ~2,3 ms por quadro.
- **Queries no Ocarina:** um report por draw (47 mil/s; `CounterReport` 2,9% da trás). É o `0x6c3` de 7.3: `report_semaphore.query`
  (`maxwell_3d.h`, 0x1B00 / 4 + 3; verificado), e o `0x556` é `render_enable.mode` (render condicional, 1,0%).
- O resto é difuso: nenhuma função da trás passa de 2% fora do que está acima.

**Itens, na ordem (tetos por quadro, hipótese salvo indicação):**

| # | Item | Teto | Classe | Estado |
| --- | --- | --- | --- | --- |
| 1 | E2a: resposta "segurada" sem trava | FE até ~7 ms; Ocarina ~0 | contrato | 11; protótipo com o codador |
| 2 | DT: arrays de tabela em descriptor set próprio, guardado junto dos descritores reaproveitados | FE ~2,3 ms na trás e ~15 pontos do worker | localizada com desenho curto (muda a tradução: revisão de cache) | `aberto`; desenho depois de E2a |
| 3 | UM: memória unificada, que tira a cópia e o rastreio de página dos buffers; o "uniforme por comando" (UC) fica para depois dela | Ocarina e FE: os ~20% de buffers da trás e a trava do jogo | contrato, estrutural | `unified-memory-plan.md`; sonda UM-0 primeiro |
| 4 | **MD: leituras de memória de macro sem o dreno** (porte do Fritchii: leitura encaminhada de upload de uniforme ainda na fila, e foto das páginas lidas com a posição do anel) | Ocarina: frente e trás deixam de se alternar; até a trás ociosa (~13 ms com estatísticas, ~6,6 sem) mais a espera de GPU de cada leitura | contrato (comandos exatos; split) | `aberto`; levantamento da referência primeiro (14) |
| 5 | memo da tabela compacta por bytes de handle | Ocarina ~1 ms | localizada | `aberto` |
| 6 | DP2, DP3, DP5 | ver 7.3 | contrato | adiados |

**Estruturais, registradas para não se perderem:**
- **Memória unificada** (`perf-ledger.md` 7, ideia 3): ligar a memória do jogo como buffer com
  `VK_EXT_external_memory_host`. As duas placas do usuário têm a extensão, com alinhamento de 4 KiB
  (`reference/host-rtx5060ti-610.88`, `reference/host-rx9070xt-2.0.416`; verificado nos perfis guardados). Tiraria
  cópias, rastreio de escrita e a trava de E2. Dois obstáculos de contrato: o uniforme por comando precisa de ordem
  de comando (a escrita na memória não pode ser vista por draws já gravados), e o fence do jogo teria de esperar a GPU
  do host de verdade. Não é para agora.
- **Perfil da referência:** um perfil de CPU do Fritchii na mesma cena, com PDB, mostraria função a função onde os
  nossos ~40% a mais por quadro estão. É a medida que mais encurtaria a busca; depende de o usuário compilar a cópia.

As listas "aproveitar a obra", "o que não entra" e "riscos" do plano do draw guardado estão no registro, rótulos 8, 9 e 10.

## 11. E2a: a resposta "segurada" sem a trava dos caches (planejador, 2026-11-15; rascunho para o revisor; sobre `b1c6ec60`)

**Classe:** contrato (sincronização entre as threads do jogo e a trás). **Estado:** `em desenho`. O protótipo entra
no `dev` como experimento declarado com padrão `lock` (nada muda sem a chave), para um build só do usuário trazer a
medida por núcleo e o A/B; o revisor recebe desenho e diff juntos, e o padrão só muda depois disso.

**Problema (medido em 7.4; caminho verificado no código, levantamento de subagente conferido nos pontos citados).**
Toda escrita do jogo em página de cache da GPU, fora da última página segurada do núcleo, entra em
`RasterizerVulkan::OnCPUWrite`, pega `buffer_cache.mutex` e pergunta a `BufferCache::OnCPUWrite`. No FE: 100 mil/s
respondem "segurada" (uma trava) e 23 mil/s "escrita" (duas travas, a de buffers e a de texturas): 146 mil travas/s
contra uma trás que segura as duas 40% do tempo. A resposta "segurada" só lê `IsRegionRegistered` e
`memory_tracker.IsRegionGpuModified`, e depois da trava solta o núcleo faz `Collect`, que não usa trava.

**O que já foi tentado, e por que isto é outra coisa.** `EDEN_CPU_WRITE_PAGES=16` (`back-thread-split-plan.md` 3.13)
lembrava 16 páginas por núcleo e segurava sem perguntar: 140 → 31 mil travas/s, +2,5% de draws/s, e o usuário viu o
jogo "parecer 10 FPS". Ele **adivinhava** a resposta e segurava escritas em páginas que tinham deixado de ser da GPU.
Na época a trás era o limite (43 ms por quadro); hoje ela tem folga (7.4). O Fritchii (`a34e72fe`, `e423d1bd`,
`c737012e`; `docs/reference/fritchii-v5.8.4-4f5c531`) segura **toda** escrita sem perguntar (EXP35=2), só em título de
Switch 2: muda quando a escrita chega aos caches, precisou depois de uma barreira para download que pousa sobre escrita
não aplicada, e liga por tipo de título. Não é seguido: aqui a resposta continua a mesma, só deixa de custar a trava.

**Mecanismo.**
1. **Espelho por página:** um mapa de bits atômico, 1 bit por página de 4 KiB do espaço de dispositivo (a granularidade
   do `WordManager`: `BYTES_PER_PAGE`), do buffer cache, na forma de `gpu_written_pages.h` com `Clear` (ampliar o que
   existe, não criar paralelo). **Invariante:** bit ligado ⇒ a página tem o bit GPU do tracker, está dentro de um
   buffer registrado e não é página de lista conhecida do `gpu_written_registry`. É conservador: bit desligado não
   afirma nada e cai na trava de hoje.
2. **Quem escreve:** só quem já tem `buffer_cache.mutex`, no mesmo trecho crítico da mudança que espelha. Liga: onde o
   tracker liga o bit GPU (`MarkRegionAsGpuModified`: `MarkWrittenBuffer` e `DMACopy`), para as páginas dentro de buffer
   registrado e fora de lista. Desliga: onde o tracker limpa o bit GPU (`ForEachDownloadRange` com `clear`,
   `ForEachDownloadRangeAndClear`, `UnmarkRegionAsGpuModified`), ao tirar o registro de um buffer (a faixa dele) e ao
   registrar página de lista. O espelho fica junto do tracker para toda mutação do bit GPU passar por um lugar só.
3. **Quem lê:** a thread do jogo, em `HandleRasterizerWrite`, antes de `OnCPUWrite`: se **todas** as páginas da escrita
   têm o bit, o resultado é "segurada" (o mesmo `last_address`, o mesmo `Collect`); senão, o caminho de hoje. Leitura
   relaxada, sem trava. A consulta chega pelo GPU ao rasterizador como chamada que só lê o mapa.
4. **Por que é a mesma resposta.** Buffers são alinhados a 64 KiB (`CACHING_PAGEBITS`), então página de 4 KiB com bit
   GPU dentro de buffer registrado está inteira dentro dele: `IsRegionRegistered` e `IsRegionGpuModified` valem para
   qualquer faixa da página. A corrida que sobra (a trás limpa o bit entre a leitura e o `Collect`) já existe hoje
   entre soltar a trava e o `Collect`; `CachedWriteMemory` já trata a escrita segurada cuja região deixou de ser da GPU.
5. **Política L4** `held_write_answer = lock | mirror`, **experimento declarado** (`AGENTS.md` 4): padrão `lock`, em que
   nada muda (o espelho nem é mantido); `mirror` é o braço novo do A/B. Destino: virar o padrão depois da revisão do
   desenho e do diff e do A/B no FE, ou sair do código. Em `mirror` a memória de uma página por núcleo
   (`last_address`, que nunca é invalidada) não é usada: o espelho é a resposta, e o que ele não afirma vai à trava.
6. **Contadores (não falha em silêncio):** "segurada" continua contada; soma-se quantas saíram do espelho. Com
   `verify` nas estatísticas, o acerto do espelho também pega a trava e faz a mesma pergunta por uma consulta sem
   efeito (não por `OnCPUWrite`, que aplicaria a escrita): divergência contada e logada (só a corrida do item 4 a
   explica; esperado perto de zero).

**Conferido no código (planejador, `a6f9262e`):** `WordManager` tem 1 bit GPU por página de 4 KiB (`BYTES_PER_PAGE`);
`IsRegionGpuModified` responde "algum bit GPU na faixa, fora das páginas com o bit Untracked" (correção do
codador em 11.3: o espelho segue essa resposta efetiva e também é limpo quando uma marca de CPU esconde o bit GPU); buffers nascem alinhados a `CACHING_PAGESIZE` (64 KiB, ou 4 KiB
com `YUZU_LEGACY`) em `CreateBuffer`; o bit GPU só é ligado por `MarkWrittenBuffer` e `DMACopy` e limpo pelas três
funções do tracker citadas; o registro sai em `ChangeRegister<false>`; página de lista entra por
`RegisterGpuWrittenListPages` e se consulta por `IsListPage`; na resposta "segurada" a trava só serve às duas
leituras e ao contador de lista (`CpuWriteOverListWords`), que fica exato porque página de lista não entra no espelho.

**Donos, threads, lifetime, erro.** Dono: o buffer cache (vive e morre com ele; as threads do jogo já chamam o GPU no
mesmo ponto hoje). Escritor: quem tem `buffer_cache.mutex`. Leitor: threads do jogo, relaxado. Endereço fora do mapa:
responde "não", cai na trava. W1 e P0 intactos (o `Collect` é o mesmo, por núcleo). A frente do split não ganha
consulta a cache. Comandos: nada muda; página de lista fica sempre na trava, com o contador de 15.13 como está.

**O que não muda:** as respostas "não registrada" e "escrita" (continuam na trava; são 46 mil travas/s no FE, item
seguinte se a medida pedir); a leitura do jogo (`GetFlushArea`); o grão de 4 B; quando as escritas seguradas são
aplicadas.

**Testes** (ampliar `memory-tracker-harness` e `storage-cache-harness`): sequência aleatória de marcar, baixar com
limpeza, registrar, tirar registro, registrar página de lista, com o oráculo "bit ⇒ resposta travada é segurada" em
toda página a cada passo; caso que prova que o bit liga (o caminho não é vazio); mutações: não limpar no download, não
limpar ao tirar o registro, ligar em página de lista, exigir uma página só numa escrita que cruza duas; TSan com
leitor e escritor.

**Aproveitar a obra:** leitura sem trava para página sem imagem e sem bit GPU (`a34e72fe`, `GetFlushArea`): fica para
depois, porque `NoteCpuRead` alimenta o copy-back em título de Switch 2 e as áreas de leitura por núcleo não têm
invalidação (a conferir; pode ser defeito vivo). A resposta "escrita" sem trava: depois, com a medida por núcleo.

**Medida e aceite (Windows, FE na praça, mesmo dia, `mirror` contra `lock`):** `Cache locks: OnCPUWrite` cai pela
parcela segurada (~100 mil/s); FPS e cauda; o usuário confere que o movimento não ficou irregular (o sintoma de 3.13);
Ocarina e Bananza sem piora. **Antes do código**, uma medida só de estatística: a espera de `OnCPUWrite` por núcleo
(7.4 soma todos); se o núcleo 0 esperar perto do que lhe falta de CPU no quadro (~19 ms), o ganho esperado é grande; se
esperar pouco, este item cai de prioridade. **O que derrubaria:** irregularidade vista de novo; divergência do
`verify` fora da corrida; a trava de "escrita" dominar a espera do núcleo 0.

O relato da medida por núcleo (a linha `Lock waits by guest core`, nível completo, grupo `held`) está no registro,
rótulo 11.2.

O relato do protótipo de E2a (os pontos que ligam e limpam o espelho, o texto das linhas, o que não compila na nuvem)
está no registro, rótulo 11.3.

Padrão `mirror` desde `35d99b41` (decisão de 15; `lock` selecionável com `EDEN_POLICY=held_write_answer=lock`).
Devido antes do `main`: A/B formal contra `lock` no FE, mais Ocarina e Bananza com `mirror`.
Voltaria a `lock`: movimento irregular no FE, defeito de imagem em outro jogo, divergência do `verify` fora da corrida.

## 12. DT: arrays de tabela em descriptor set próprio (planejador, 2026-11-15; rascunho de desenho curto para o revisor; sobre `9cf4ed0e`)

**Classe:** localizada com desenho curto (cria mecanismo e muda a saída da tradução; `docs/roles/planner.md` 2).
**Estado:** `em desenho`; não foi ao codador.

**Problema (medido, 7.5):** no FE, 6,9 mil draws/s ligam ~2.950 descritores de tabela em ~2,9 arrays. Os descritores
de cada array já são reaproveitados em 83% das vezes (`CompactTextureTable::descriptor_cache`, validado por carimbos de
views, de samplers e pela geração de views), mas são copiados para a fila do draw, comparados, guardados de novo e
reescritos pelo driver, porque o array mora no set 0 com os uniformes, que mudam a cada draw (`sets kept 0/s`).

**Mecanismo.**
1. **Tradução:** o descritor de textura com `buffer_source.enabled` (o array que o backend trata como tabela) recebe
   `DescriptorSet = 1 + n` e `Binding = 0`, com `n` contado entre os estágios do pipeline, até um limite que vem do
   perfil (`Profile`); acima do limite, e em compute, fica no set 0 como hoje. Limite 0 reproduz a saída de hoje.
2. **Layout:** `DescriptorLayoutBuilder` produz o layout do set 0 sem esses arrays e um layout por array; o set 0
   volta a caber no caminho de push quando tem até `maxPushDescriptors`. O limite é 0 quando o pipeline usaria
   descriptor buffer (os layouts de um pipeline não misturam os dois modos) ou quando `maxBoundDescriptorSets` não
   comporta.
3. **Set guardado por array:** junto de `descriptor_cache` fica o `VkDescriptorSet` escrito com aquelas palavras. Com
   o array reaproveitado como está (a condição `same_banks` de `PushImageDescriptors`, a mesma de hoje), o draw só
   liga o set. Com remendo ou falta, as palavras são refeitas como hoje, um set novo é alocado e escrito, e o antigo é
   aposentado pelo mecanismo de destruição adiada que já existe (um draw gravado pode ainda citá-lo). Os sets vêm de
   um pool próprio do pipeline, não do alocador por quadro.
4. **Ligação:** os sets de tabela são ligados numa chamada, a partir do set 1, quando mudam ou quando o pipeline é
   ligado. O estado de reescala por textura (`RescalingPushConstant`) continua vindo de `descriptor_cache.rescaled`.

**Donos, threads, lifetime, erro.** Tudo na trás, sob as travas de hoje; o set é do pipeline (morre com ele) e a
validade é a das palavras: carimbos e geração de views iguais. View ou sampler destruído muda a geração, e o set
antigo não é mais ligado. Falha de alocação do pool: não há caminho alternativo, porque o array
não está no set 0; o draw é recusado com erro contado e logado (como `Failed to reserve descriptor memory`).

**O que não muda:** o que cada elemento amostra; a resolução de handles, views e samplers; os pipelines sem tabela;
compute; OpenGL; o caminho de descriptor buffer.

**Revisões e testes:** `TRANSLATION_REVISION` e o `CACHE_VERSION_BASE` do Vulkan sobem, `fingerprint.sh write` no
mesmo commit. A decisão "reaproveita o set" sai como função pura testada com mutações (carimbo, geração, tamanho);
caso de tradução com limite 0, 1 e N conferindo set e binding de cada descritor; `native-shader-harness` e
`fingerprint.sh check`. Política L4 `table_descriptor_sets = split | single` enquanto o A/B não é feito.

**Medida e aceite (Windows):** FE na praça, `split` contra `single`: `sets kept`/`rewritten`, KB copiados e guardados
por draw, ocupação do worker, FPS e cauda; imagem igual nos quatro jogos (as tabelas são de materiais e de luzes).
**O que derrubaria:** driver que custe mais para ligar vários sets do que para reescrever um; imagem diferente.

## 13. Esperas de GPU por origem (GW)

Medida só de estatística, `entregue`: a linha `GPU waits off the back thread by origin` (nível completo, grupo `held`,
depois de `Back thread waits`) separa as esperas de `Wait(tick)` fora da trás por origem (fence, apresentação, runtime
do cache de buffers, outras) e as threads do jogo em `WaitForSyncOperation` por núcleo. A especificação e o relato do
codador estão no registro, rótulos 13 e 13.1; a leitura dos perfis sem estatísticas, no rótulo 7.4.

## 14. MD: leituras de memória de macro sem o dreno (planejador, 2026-11-15; desenho próprio, em rascunho; a versão anterior está no registro)

Direção do usuário (2026-11-15): desenho próprio, sem seguir os forks; eles e os logs servem de leitura. A referência
(Fritchii `v5.8.4`, `FrontDmaRead`) descreve o mesmo problema ("the front and the back took turns") e não é copiada:
lá a frente consulta caches com a trás rodando, o que aqui não se faz (`AGENTS.md` 4).

**Problema (verificado no código, medido em 7.5):** a macro nativa lê memória por FIFO DMA e a frente faz
`split.Drain` antes de **cada** leitura (`Maxwell3D::FrontRunMacro`, `memory_read`): ~1.250 por quadro no Ocarina. O
valor exato de uma leitura é o da memória do jogo depois de (a) tudo o que foi mandado antes ter rodado na trás e
(b) os caches terem descarregado o que guardam da faixa.

**Mecanismo (rascunho de desenho para o revisor; classe contrato: split e comandos).** Só a frente decide, com dados
dela e com dois números que a trás já publica sem trava (`consumed` do anel e a geração do mapeamento).
1. **Posição:** cada entrada mandada tem posição (`GpuSplit::CommandCapturePosition`).
2. **Escritas anotadas, com faixa em endereço de dispositivo:** palavra de upload de uniforme (com o valor) e report
   (16 bytes no endereço do report). **Escritor sem faixa:** qualquer outra entrada que a tabela de 14.2 classifique
   como escrevendo memória do jogo ou fazendo um cache descarregar nela (outros motores, upload inline, chamadas
   adiadas), mais dispatch de compute. Mudança de mapeamento (`MemoryManager::CommandMapGeneration` diferente da que
   a foto guardou) e espera de nível de host (`wait_for_idle`, entrada de lista com bit de sync) derrubam todas as
   fotos.
3. **Foto por página de dispositivo:** numa leitura que drena, a frente (com a trás parada, como hoje) descarrega as
   páginas inteiras lidas, buffers e reports pendentes, lê, e guarda a página com a posição e a geração do
   mapeamento. Tabela pequena de tamanho fixo; sem lugar, não guarda.
4. **Leitura seguinte, na ordem:** página sem foto, geração diferente, escritor sem faixa ou dispatch desde a foto,
   ou escrita anotada sobre as palavras lidas que não seja upload cobrindo todas: caminho de hoje (dreno, descarga,
   foto nova). Todas as palavras cobertas por uploads anotados desde a foto: o valor vem dos uploads. Nada disso: lê a
   memória do jogo direto (`ReadBlockUnsafe`), sem dreno.
5. **Draws não derrubam a foto.** Argumento: no hardware a macro lê quando o processador de comandos passa por ela,
   sem esperar o pipeline dos draws anteriores; o que um shader escreve só é garantido à macro depois de uma espera
   de nível de host, e essa derruba as fotos (item 2). O dreno de hoje entrega à macro dado mais novo do que o
   hardware garante. **É hipótese sobre o hardware**: fica dita aqui para o revisor e o usuário decidirem; a
   conferência do item 6 mede o caso em jogo.
6. **Política L4** `macro_memory_reads = drain | verify | snapshot`, experimento declarado com padrão `drain` (nada
   muda). `verify`: decide como `snapshot`, mas no acerto também drena, descarrega e relê, usa as palavras drenadas
   (o jogo se comporta como em `drain`) e conta quantos acertos teriam dado palavras diferentes, com linha de log
   limitada. `snapshot`: o mecanismo. Linha de estatística com leituras, acertos, encaminhadas e faltas por razão.

**Classes de entrada, fechadas com a tabela de 14.2 (planejador, 2026-11-15):**
- **Escrita anotada com faixa:** palavra de upload de uniforme (com o valor; encaminhável); report do 3D (16 bytes);
  semáforo do puller que escreve (`ProcessSemaphoreTriggerMethod` com `WriteLong` e `ProcessSemaphoreRelease`: 4 ou
  16 bytes no endereço do semáforo, que a frente tem nos registradores do puller).
- **Escritor sem faixa (derruba todas as fotos):** entrada para motor que não é o 3D nem o compute; `launch_dma` e
  `inline_data` do 3D; o `upload_state.FlushPartial` adiado do compute; mudança da geração do mapeamento; espera de
  nível de host (`wait_for_idle` do 3D e do puller, `NoteListCut`).
- **Dispatch (derruba todas as fotos, nesta etapa):** entrada para o motor de compute.
- **Não derruba:** draws (item 5) e as chamadas adiadas que só fazem cache descarregar (`FlushRegion`, fim de lista,
  fences: acquire, increment, `RefCnt`). Argumento: a foto descarregou as páginas inteiras; dado de GPU novo nelas só
  nasce de dispatch (derruba), de report (anotado byte a byte) ou de draw (item 5), e descarregar não cria dado novo.
- Só o motor 3D lê memória em macro (`KeplerCompute` não tem leitura); as fotos são do estado da frente do 3D.

**Donos, threads, lifetime, erro.** Todo o estado é da frente (posições, tabela de escritas, fotos), nasce e morre com
o estado da frente do motor 3D e é limpo quando o split para. A frente não consulta cache nem scheduler fora da
leitura que drena. Leitura fora de faixa mapeada: como hoje (falha da macro). W1 e P0 não são tocados.

**O que não muda:** o que uma leitura drenada devolve; as outras razões de dreno (acquire, fence, lista); os caches.

**Testes:** o núcleo de decisão é o cabeçalho puro de 14.1, estendido (mutações: ordem das razões, foto não refeita,
encaminhar com palavra descoberta, geração ignorada, espera de host ignorada); caso de sequência com oráculo "o que a
leitura sem dreno devolve é o que a drenada devolveria" num modelo de memória com uploads, reports e dispatch.

**Medida e aceite (Windows):** Ocarina na sacada com `verify`: zero palavras diferentes e a taxa de acerto; depois
`snapshot` contra `drain`: FPS, cauda, drenos de `macro memory` por segundo, imagem (oclusão por objeto: objetos que
somem ou piscam seriam o sintoma). Os outros três jogos com `verify`. **O que derrubaria:** diferença no `verify`;
objeto piscando com `snapshot`; taxa de acerto baixa.

**O que os logs guardados da referência mostram (medido por ela; `logs/2026-11-12-noite-23e3908/anexo-fritchii-v5.8.4-gpu-profile.txt.gz`,
Ocarina na vista da cabana, 41 a 42 FPS, ~1.780 draws por quadro):** 1,03 milhão de leituras de macro sem dreno contra
105 mil drenadas (91% sem dreno; faltas: 74 mil por compute ou cópia, 17 mil por escrita anotada, 13 mil sem faixa);
a frente dela espera a trás em leitura de macro 3,2 mil vezes/s (136 ms/s), contra 22,9 mil/s e 322 ms/s aqui. A
trás dela fica ~85 a 90% ocupada (846 ms/s de trabalho), isto é, o quadro de 24 ms é quase só a trás: frente e trás
trabalham juntas. Por draw, tudo somado, a trás dela gasta ~11,5 µs; a nossa, sem estatísticas, ~10 µs na sacada. **A
diferença contra a referência não é mais o custo por draw: é a sobreposição.** Se MD levar o quadro do Ocarina a
perto do trabalho da trás (~32 ms na sacada com `cut`), são ~30 FPS no lugar de 20 (teto, hipótese).

A especificação da simulação MD-0 está no registro, rótulo 14.1.

O relato da simulação MD-0, com a tabela de chamadas adiadas e a lista de métodos 3D classificados (primeira versão
de ED), está no registro, rótulo 14.2; a especificação dela, no rótulo 14.1.

### 14.3 Relato: protótipo de MD (codador, 2026-11-15; `d2be8b21..d3568e4e`)

```text
Item: MD, protótipo (14). Commits: `d2be8b21..6219f20a` (7 commits: política, Tracker, núcleo puro, notas da frente, caminho de leitura, linha, stubs do command-list-harness). Relato: `draw-path-plan.md` 14.3.
Harnesses: frame-stats-harness: 160 casos / 137.686 asserções (base 136 / 6.523), -O2, TSan e ASan+UBSan, 24 casos novos (`[macro-read-md]`); cq-harness: `fsn` 8 casos / 459 asserções (base 4 / 138), -O2 e ASan, 3 ordens;
  policy-harness: 73 casos / 1.082 asserções (base 72), -O2 e ASan, 3 ordens, mais os cenários isolados; back-stats-harness: 24 casos / 788 asserções (1 falha, a da base; base 23 / 759), -O2 e ASan, 3 ordens.
Mutações: 139 de 139 derrubadas por asserção (política 5, `macro_read_sim.h` 33 das quais 1 nova, `macro_read_md.h` 54 e Tracker pelo teste novo 23, `front_sim_note.h` 19 das quais 8 novas, linha 5); controles sem mutação: 0 de 24 (md), 0 de 10 (sim), 0 de 8 (fsn), 0 de 73 (policy), 0 de 24 (back-stats, sem o caso `perf-report` da base).
  Cobrem: ordem das razões, encaminhar com palavra descoberta, encaminhar o upload mais velho, geração ignorada, espera de host ignorada, escritor sem faixa e dispatch sem derrubar, semáforo sem nota, foto refeita no acerto do `verify`, `>=`, candidato tomado depois do dreno, `drain` tocando o mecanismo.
msvc-check (`origin/dev`): 17 file(s): 17 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)
Não compilou na nuvem: `gpu_split.cpp`, `maxwell_3d.cpp`, `kepler_compute.cpp`, `puller.cpp`, `dma_pusher.cpp` (os cinco só pelo `msvc-check`); `back_thread_stats.cpp` compila no back-stats-harness.
Só o Windows confirma: o anúncio e a linha; `verify` com zero diferenças e a taxa de acerto no Ocarina; que `FlushRegion` das páginas inteiras depois do dreno é seguro na frente; que os pontos de nota abaixo cobrem tudo o que escreve (o teste é um modelo, não o jogo).
Custo esperado (padrão `drain`): nenhum objeto; um teste de bool por entrada 3D (`FrontNotes`, no lugar do teste do ponteiro da simulação) e por entrada de outro motor; um teste de ponteiro em `NoteListCut`, no `WaitForIdle` do puller, nos dois semáforos do puller (`GpuSplit::Get()` e `MacroMd()`), nos dois `FlushPartial` do compute e em cada entrada 3D que o `DmaPusher` manda direto; por leitura de macro, uma estrutura de três ponteiros na pilha e um teste de nulo. Nada medido no jogo.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Textos exatos.** Início da divisão (só com `verify` ou `snapshot`): `[MacroMemoryReads] macro_memory_reads={snapshot|verify}: the front answers its macro memory reads {without the drain when nothing sent since the last drained read can have changed the words|as snapshot would but still drains and returns the drained words, counting the differences} (docs/draw-path-plan.md 14.3); statistics line {on|off}`. Diferença do `verify` (aviso, `LogBudget{8}`: 8 primeiras, depois potências de 2): `[MacroMemoryReads] verify difference: the macro read at GPU address {:#x} word {}: snapshot would have returned {:#010x}, the drained read returned {:#010x}; {} in this session`. Linha (nível completo, grupo `engine`, logo depois da de MD-0, só com mecanismo): `Macro memory reads (MD, draw-path-plan 14.3; macro_memory_reads={mode}): reads {}/s, {:.1f} words each; answered without the drain: hits {}/s, forwards {}/s; drained: misses {}/s (no snapshot {}/s, map generation {}/s, unranged writer or host wait since {}/s, compute dispatch since {}/s, table collision {}/s, noted write that is not an upload over all the words {}/s), not translatable, unaligned or empty {}/s; noted per s: upload words {}/s, other ranged writes {}/s, unranged {}/s; snapshot pages {} ({} replaced by another page)` e, só no `verify`, `; verify: checks {}/s, reads with different words {} in the window and {} in the process`. `[Policy] effective` ganha `macro_memory_reads=drain (origin: default; compat; boundary: process)` por último; `verify` e `snapshot` saem `experimental`. Com `drain` nenhuma linha muda nem aparece.
- **Pontos que anotam** (`position` lida depois do `Commit`; todos pelo `Mechanism`): upload de palavra (valor, endereço antes do incremento) e report 16 bytes, `Maxwell3D::FrontWrite` e `Maxwell3D::FrontCallMultiMethod` via `Maxwell3D::NoteFrontEntry` e `FrontSimNote::NoteSent`; semáforo 4 bytes (`IsAFence`) ou 16 (`HasTimeout`), `Puller::ProcessSemaphoreTriggerMethod` (WriteLong) e 4 bytes `Puller::ProcessSemaphoreRelease` (`puller.cpp`, `NoteSemaphoreWrite`).
- **Pontos que derrubam todas as fotos:** `launch_dma` e `inline_data` (`NoteSent`); `GpuSplit::NoteOtherEngineEntry`, chamado por `Method`, `MacroWrite` e `MultiMethod` (compute: dispatch; outro motor ou desconhecido: sem faixa); `KeplerCompute::FrontRunMacro` (os dois `FlushPartial`, por `GpuSplit::DeferUnranged`); `DmaPusher::CallMethod` e `CallMultiMethod` (entrada direta a um 3D que não roda macros na frente, `GpuSplit::NoteUnnoted3DEntry`); escrita ou página que não traduz e upload não alinhado (`Mechanism::NoteUpload`, `NoteWrite`); mapeamento (`Reason::Generation`, na leitura). Esperas de host, que derrubam as fotos tiradas antes delas (`Tracker::NoteHostWait`): `wait_for_idle` do 3D (`NoteSent`), `BufferMethods::WaitForIdle` (`Puller::CallPullerMethod`) e `GpuSplit::NoteListCut`.
- **Desvios e lacunas decididas:** (1) a espera de host não tem posição que a distinga de uma foto tirada na mesma posição, então conta por época (`host_epoch`, cada foto guarda a sua); posição `>` fica para entradas. (2) A chave de geração leva o id do gerenciador de memória nos bits altos (`MemoryTranslate::Generation`): uma foto de um canal não vale para a leitura de outro. (3) Entrada direta a um 3D que não roda macros na frente (lacuna de MD-0, 14.2) passou a ser sem faixa no `DmaPusher`. (4) Tabela de fotos de 16.384 células mapeadas direto: a troca de página substitui (a antiga fica sem foto) e conta em `replaced`; escritas 65.536 células. (5) A foto da falta usa a posição de `CommandCapturePosition()` depois do dreno e a geração lida antes de traduzir. (6) O `Readable` do ambiente repete `ReadMacroMemory` (alinhado e `IsFullyMappedRange`), então leitura vazia, não alinhada ou não mapeada vai ao caminho de hoje sem decisão (`untranslated`). (7) A simulação MD-0 continua como estava e, com `snapshot`, seu texto "every read still drains" deixa de ser verdade; os números dela seguem sendo a classificação da sequência. (8) `Reason::Generation` ficou no fim do enum para a linha de MD-0 não mudar de coluna. (9) O `command-list-harness` não compila na base: os stubs novos (memory manager e `NoteFrontEntry`) não foram exercitados.
- **Surpresas:** o `verify` conta uma diferença por leitura (a primeira palavra); numa leitura que cruza páginas a foto vale por página, com a razão global da mais antiga. O oráculo aleatório passou a ser sensível a remapeamento só depois de o modelo aplicar as escritas pendentes pelo mapa do momento do dreno, como a trás.
- **Correção de 2026-11-16:** `GpuSplit::NoteEngineSwitch` classifica pelo `BackStats::engine_registry`, que `DmaPusher::NoteBoundEngine` só enchia com a linha completa de `engine`: sem estatística todo motor era `Unknown`, toda entrada um escritor sem faixa e toda foto caía (Ocarina a 5 FPS com `snapshot`).
  Agora o bind enche o registro também com a política diferente de `drain` (`DrawPathStats::NoteBoundEngine`, teste puro em `draw_path_stats.cpp`, derrubado por mutação). Com `drain` e sem estatística nada roda a mais.
  Conferido: o `verify`/`snapshot` e a E2a (`held_write_answer=mirror`) não leem mais nada que só exista sob `BackStats::Enabled()`/`Probes` (`MacroWriteScope` e os contadores são só estatística).

### 14.4 Fotos sem a geração global, e `snapshot` como padrão (planejador, 2026-11-16; desenho fechado)

**Problema (medido, 15):** das ~2 mil leituras/s que ainda drenam no Ocarina, ~1,4 mil são "map generation". A geração
é um contador global: `MemoryManager::Map`, `MapSparse` e `Unmap` (só os três; `memory_manager.cpp`) sobem 2 por
mudança, chamados pelos ioctls de `nvhost_as_gpu.cpp` (levantamento de 2026-11-16, verificado). Qual ioctl dá ~700
mudanças/s é hipótese (`NativeRemap` por entrada).

**Fato que resolve (verificado em `macro_read_sim.h` `Tracker` e `macro_read_md.h` `AnswerRead`):** a foto é uma marca
de validade por página de **dispositivo** ("a memória do jogo desta página está em dia com a GPU até a posição P"), e
o acerto lê a memória na hora (`ReadUnsafe`). O mapeamento só entra na tradução do endereço da GPU para a página de
dispositivo, e as escritas anotadas já são guardadas por endereço de dispositivo. Mudar o mapa não muda o conteúdo de
página nenhuma.

**Mecanismo:** a foto deixa de guardar a geração e passa a guardar só o id do gerenciador (um canal continua sem
valer para outro). O memo de tradução de `Mechanism::DeviceAt` continua com a geração inteira, lida antes da
caminhada (o protocolo de `map_generation.h`): geração nova custa uma caminhada da tabela, não um dreno. Leitura cuja
página da GPU passou a apontar para outra página de dispositivo cai na foto dessa outra (ou em "no snapshot").

**O que fica relaxado (hipótese declarada):** escrita anotada pelo mapa de quando foi mandada e executada pela trás
depois de um remapeamento do mesmo endereço cairia noutra página sem a frente saber. A geração global cobria isso por
acaso. Não é exposição nova: a trás traduz na execução **tudo** o que desenha, então um jogo que remapeia sob comando
em voo já quebra vértice, textura e uniforme. **Derrubaria:** diferença no `verify`.

**Padrão:** `macro_memory_reads=snapshot` passa a ser o padrão no `dev` (evidência: `verify` com 0 palavra diferente
em 21 mil leituras/s no Ocarina, 15; decisão do usuário de 2026-11-16 em `plan.md`). `drain` e `verify` continuam
selecionáveis. Devido antes do `main`: `verify` nos outros três jogos e o A/B. **Voltaria a `drain`:** objeto
piscando ou sumindo, diferença no `verify` em qualquer jogo.

**Testes:** foto sobrevive a uma mudança de geração que não mexe na tradução (acerto); tradução mudada lê a foto da
página nova, nunca a da antiga; memo sem a geração (mutação) entrega tradução velha e o teste cai; o oráculo aleatório
de `macro_read_md.cpp` com remapeamentos continua sem diferença.

### 14.5 Relato: 14.4 e 16.1 (codador, 2026-11-16; `0d049108..37343c62`)

- **Desvio:** o modo é `draws-dispatches`, não `draws+dispatches`: o validador do registro (`Token`, `common/policy.h`) só aceita `[a-z0-9_-]` em nome de modo; abrir o `+` mudaria a máquina L4.
- **Texto que mudou:** a coluna de `Reason::Generation` na linha de MD ficou `other address space` (era `map generation`); ordem das colunas igual. Aviso novo, só com modo != `off`: `[DiagSkip] diag_skip={mode}: {what}; the image is wrong on purpose and sample queries return zero (docs/draw-path-plan.md 16.1)`, `what` = `the draw calls are not recorded (everything else of each draw is prepared)` | `Draw and DrawIndirect return at entry` | `Draw, DrawIndirect and DispatchCompute return at entry`.
- **Surpresa (14.4):** o oráculo aleatório com remapeamentos passa só se o remapeamento ocorre sem entrada em voo (`pending` vazio). Com entrada em voo a hipótese declarada aparece: caso novo fixa a diferença (a escrita nota o mapa de quando foi mandada, a trás escreve pelo mapa de quando roda); o `verify` é o que a pegaria no jogo.
- **Memo:** `Generation()` da chave do memo mantém o id do gerenciador nos bits altos (o memo é compartilhado entre canais); `AddressSpace()` (só o id) é a chave das fotos.
- **16.1, lacunas decididas:** `draw-calls` também não grava o lançamento de malha (`DrawMeshTasksEXT`); `submitted` e `note_outcome(DrawRecorded)` seguem como estão (a saída conta o draw como gravado). `Draw`/`DrawIndirect`/`DispatchCompute` saltados chamam `NoteDiagSkipped`: `MaybeReport` e a contagem de draws (sem eles o relatório de estatísticas nunca sairia) e `gpu.TickWork()`. `Clear` e `DrawTexture` não são saltados.
- **Padrão `snapshot`:** com a divisão desligada (`EDEN_GPU_SPLIT` != 2, OpenGL, backend nulo) `MaybeStart` não inicia (`gpu_split.cpp` `MaybeStart`) e nenhum mecanismo é criado; a única coisa nova é `NoteBoundEngine` (`dma_pusher.cpp`) encher o registro de motores (64 posições, uma escrita por bind, sem log).
- **Não compilou na nuvem:** `vk_rasterizer.cpp`, `vk_rasterizer.h` (o `msvc-check` o marcou `checked`, sem achado).

## 15. Rodada de 2026-11-15 no Windows (planejador; `dev` `17798409`; `logs/2026-11-15-desempenho-1779840/`)

Grau: medido, uma partida por braço. As com estatísticas no nível completo valem pelos contadores, não pelo FPS; o FPS
sem estatísticas vem de capturas de tela do usuário no mesmo ponto (três guardadas; a de `fe-play` não foi guardada).

**E2a (FE, praça).** Sem estatísticas, mesmo build e mesmo ponto: `base` (nível 1) 24 FPS (41,8 ms), `fe-play` 26
(39,1 ms), `fe-play-mirror` 29 (35,1 ms; mínimo de 33,3 ms, o teto de 30 do jogo): **~4 ms por quadro, ~10%**. Com o
nível completo: travas de `OnCPUWrite` 146 mil → 57,6 mil/s; espera do núcleo 0 217 → 132 ms/s (a base confirma a
hipótese de 11: ~10 ms por quadro do núcleo principal na trava); frente esperando o jogo 170 → 101 ms/s; trás ocupada
82,9 → 89,4%. `verify`: 9 divergências no processo contra ~800 mil conferências/s, escritas de 4 ou 8 bytes em
endereços distintos ao longo de 30 s (a corrida do item 4 de 11; hipótese sustentada, não prova). Sobra a resposta
"escrita" (25 mil/s, duas travas cada). **Decisão:** `held_write_answer=mirror` vira o padrão no `dev` (faz o FE
encostar na meta; `AGENTS.md` 4), com `lock` selecionável e o A/B formal, mais Ocarina e Bananza com `mirror`,
devidos antes do `main`. **O que derrubaria:** movimento irregular no FE (o usuário ainda não confirmou andando),
defeito de imagem em outro jogo, divergência do `verify` que não seja a corrida.

**MD (Ocarina, sacada, `cut`).** `verify`: 21,1 mil leituras/s, **91% respondidas sem dreno, 0 palavras diferentes**.
`snapshot` com estatísticas: drenos de `macro memory` 21,1 mil → 2,0 mil/s, FPS igual (~19): a frente passa a ser o
limite com o nível completo (58% ocupada). Faltas que sobram: geração do mapeamento 1,4 mil/s, escritor sem faixa ou
espera de host 0,3 mil/s. **Defeito achado:** sem estatísticas o `snapshot` rodava a 5 FPS, porque a classe do motor
vinha de uma tabela só preenchida com as estatísticas; corrigido em `27f37e06` (falhou para o lado lento, não para o
errado). O FPS sem estatísticas com `snapshot` ainda não foi medido.

**GW.** A espera de `Wait(tick)` fora da trás é de fence, não de apresentação (1 µs/s): FE 106/s, 180 ms/s (8,3 ms por
quadro); Ocarina fence 155/s, 157 ms/s, mais "outras" 158/s, 57 ms/s. Nenhuma thread do jogo espera operação síncrona
de leitura. **Retirada:** a conta de 13 de que "a maior parte parece ser a apresentação" caiu com esta medida.

**UM-0.** Resultado em `unified-memory-plan.md` 4.

**Próximos:** (1) padrão `mirror`; (2) Ocarina sem estatísticas com `snapshot`; (3) por que a geração do mapeamento
muda 1,4 mil vezes/s no Ocarina; (4) o que são os fences que a frente espera no FE; (5) UM-1.

## 16. Meta: Ocarina a 60 FPS (planejador, 2026-11-16; direção do usuário: "é pra quebrar as regras", "sem medo")

Um quadro de 60 FPS tem 16,6 ms. Na sacada com `cut` o quadro tem 50 ms e ~3.170 draws. O que cada thread gasta hoje
por quadro, sem estatísticas (perfil `132327`, 7.5; medido, um perfil), e o que precisa gastar:

| Parede | Hoje, por quadro | Para 16,6 ms | O que derruba |
| --- | --- | --- | --- |
| P1: frente e trás se alternam | a frente trabalha ~12,6 ms quase toda fora de sobreposição | as duas em paralelo | MD (14): 91% das leituras já sem dreno em `verify`; falta a geração do mapeamento por página |
| P2: trabalho da trás | ~32 ms, ~10 µs por draw tudo somado | ≤ ~14 ms: ~4,4 µs por draw, ou o mesmo trabalho em vários gravadores | (a) UM tira cópia, rastreio e invalidação dos buffers (~23% da trás); (b) draw como pacote imutável com estado resolvido por chave e sets guardados: a trás deixa de reexecutar ~45 escritas de registrador e de re-resolver bindings por draw; (c) gravação dos comandos do Vulkan em paralelo por trechos, que só é possível depois de (b) |
| P3: a frente espera fences | ~8 ms | perto de zero | com UM o dado da GPU já está na memória do jogo: some o download; sobra esperar a placa, uma vez por quadro |
| P4: a thread principal do jogo | 46 ms de CPU, dos quais ≥ 11 ms lendo o relógio e memória pelo caminho lento; quanto do resto é espera em laço não se sabe | ≤ 16 ms | medir o teto com a trás de graça (16.1); leitura lenta some com UM |

Ordem de ataque: P1 (pronto para ligar) → medir os tetos (16.1) → UM (P2a, P3, parte de P4) → pacote de draw (P2b) →
gravação em paralelo (P2c). Cada passo entra no `dev` ligado por padrão assim que a conferência dele der zero
diferença num jogo; revisão em lote no fim; o que quebrar volta por política.

### 16.1 Medir os tetos antes de cavar (classe localizada, só diagnóstico, desligado por padrão)

Política `diag_skip = off | draw-calls | draws | draws-dispatches`, lida uma vez pelo rasterizador do Vulkan:
- `draw-calls`: `RasterizerVulkan::PrepareDraw` faz tudo (pipeline, bindings, descriptors) e só não grava a chamada
  de draw. Tira o custo do driver e da placa por draw; o que sobra na trás é preparo nosso.
- `draws`: `RasterizerVulkan::Draw` e `DrawIndirect` voltam na entrada. A trás ainda processa registradores,
  uniformes, macros, clears e apresentações. O FPS é o teto de qualquer corte no draw; o resto do quadro é frente,
  jogo e esperas.
- `draws-dispatches`: também `DispatchCompute`.

**Interferência declarada:** imagem errada de propósito; queries de amostras dão zero (o jogo pode esconder ou
mostrar mais objetos e mudar a carga); nada que um draw ou dispatch escreve chega à memória. Só serve para ler FPS e
a repartição do quadro. Uma linha de aviso no início dizendo o modo; `off` não muda nem acrescenta linha.
