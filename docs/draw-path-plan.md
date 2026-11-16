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
| CL1 | cortes locais 1: chave do pipeline, bind de índice, push de reescala, contador ID-0 (`draw_shortcuts`) | `entregue`; item 3 (views sem zerar) não feito; A/B e linha `Draw shortcuts` no Windows devidos | 18.2, 18.4 |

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

## 17. O perfil do Ocarina relido para os 60 (planejador, 2026-11-16; perfil `132327` de `logs/2026-11-15-perfis-dbbc07c/`, sem estatísticas, 20,7 s, uma partida; levantamento por subagente, conferido por amostragem)

Por quadro de 50 ms (medido; 1 amostra = 1 ms de CPU):

| Thread | ms/quadro | O que é |
| --- | --- | --- |
| jogo, núcleo 0 | 46,7 | código do jogo 30,0; leitura de relógio (`GetCNTPCT`, callback do JIT a cada leitura) 6,7; leitura de memória pelo caminho lento (`Read32` → `HandleRasterizerDownload`) 5,8; SVCs 2,1 (só `SignalToAddress` e `WaitForAddress`) |
| jogo, núcleos 4 e 5 | 39,5 e 38,6 | 88% código do jogo, quase sem callbacks |
| trás | 38,6 | ociosa em laço 6,6; `PrepareDraw` 16,1 (5,3 µs por draw; `ConfigureImpl` 12,4); compute 5,6 (uploads inline 2,7; dispatch 2,3); escritas de registrador e despacho do anel ~3,2; clear 1,1; reports 1,1 |
| frente | 28,2 | girando em `Drain` 15,4 (58% leitura de macro, 32% semáforo do puller); trabalho próprio 12,7 |
| worker do Vulkan | 11,7 | ≥ 61% dentro do driver; barreiras > 20% |
| `TurboMode` | 8,2 | `force_max_clock` ligado: 94% dentro do driver |
| 3 threads `bsdsocket` | 13,5 (soma) | só tráfego de acordar e dormir do kernel emulado, sem rede |

**O que isso diz:**
- **P4 (o jogo) segue em aberto, com um indício de espera em laço:** 27% do núcleo 0 são duas operações de laço de
  espera (ler o contador, ler uma palavra de página que a GPU escreve). O perfil não separa; `diag_skip=draws` decide.
- **A trás não tem um ponto quente:** metade do tempo próprio está em nós abaixo de 0,5%. Cortes locais somam, no
  máximo, ~10 ms dos 32: descritores por taxa de mudança, uniforme sem cópia (UM), `FlushCaching`, memo de handles,
  alocações de heap, uploads inline, pista rápida de registrador. Isso leva a ~45 FPS (hipótese), não a 60.
- **Para os 60 a trás precisa virar duas etapas** (estado e pacote de draw numa thread; resolução de recursos e
  gravação noutra), ou o draw precisa de um caminho de diferença (mesmo pipeline do draw anterior em 72,9% dos draws;
  texturas iguais em 75 a 85%, storage em 85 a 98%; só o uniforme muda sempre).
- **A máquina está no limite de núcleos:** 6,1 núcleos ocupados em 8 físicos, com três threads de jogo acima de 77%.

**Rota:** MD (feito; ~30 FPS esperados) → cortes locais na trás e UM (~45) → caminho de diferença do draw e a trás em
duas etapas (60). Candidatos baratos fora da GPU, se `diag_skip` mostrar o jogo como limite: `CNTPCT` emitido em
linha pelo JIT (hoje é callback mesmo com `wall_clock_cntpct`, `arm_dynarmic_64.cpp`), `TurboMode`, as threads
`bsdsocket`.

## 18. O draw passo a passo e os cortes locais 1 (planejador, 2026-11-16; mapa por subagente sobre a ponta do `dev`, conferido por amostragem; desenho fechado dos itens de 18.2)

### 18.1 O que o mapa mostrou (verificado no código, salvo indicação)

- Um draw na trás: `FlushCaching` → chave e busca do pipeline → duas travas → `ConfigureImpl` (storage, handles,
  views, buffers, uniformes, descritores, render targets) → um registro para o worker → estados dinâmicos → queries
  → a chamada de draw. Spans da partida `210106` (com estatísticas, que inflam `stage buffers` e `post configure`
  com o próprio hash): handles 8,1%, stage buffers 8,0%, post configure 5,1%, buffers 4,6%, resolve 3,2%,
  flush caching 3,1%, push images 2,8%, pipeline 1,4% do tempo de parede.
- **Roda todo draw, sem portão:** `FixedPipelineState::Refresh` (~40 registradores) e a comparação da chave inteira;
  `BindHostIndexBuffer` (toque, sincronização e um registro ao worker); o laço de `BindHostVertexBuffers`;
  `UpdateRenderTargets` preparando 8 cores e a profundidade; a releitura das tabelas de textura em buffer inteiras;
  `views.resize` zerando; no worker, as constantes de reescala e **todos** os descritores por push (90% dos draws
  do Ocarina vão pelo caminho de push; um set só, sem offsets dinâmicos).
- **Reuso que já existe e o que rende:** bancos de views e samplers (replay por imagem), memo de storage nativo
  (1,90 acertos por draw), memo de uniforme (0,50 acertos e 3,30 faltas: o endereço muda); `descriptor_cache` não
  age no Ocarina; `sets kept 0/s`.
- **O que um atalho não pode perder:** sincronização de buffer (a CPU do jogo escreve entre draws), marcas de
  escrita da GPU, `RefreshContents` de imagem, `MarkModification` dos alvos, queries. Toque de LRU basta por quadro.

### 18.2 Cortes locais 1 (classe localizada, cada um em commit próprio; política `draw_shortcuts = on | off`, padrão `on`)

Com as estatísticas completas ligadas, cada atalho também faz o caminho antigo e conta a diferença (linha
`Draw shortcuts`): partida de jogo roda rápido, partida de medida se confere. Diferença diferente de zero é defeito.

1. **Chave do pipeline só quando muda:** flag suja própria, ligada por todo registrador que `Refresh` e a montagem
   da chave leem; entradas que não são registrador (topologia do draw e o que mais a chave ler de `draw_state`)
   comparadas por valor. Limpa, com `Dirty::Shaders` limpa: o pipeline é o do draw anterior.
2. **Bind de índice só quando muda** (buffer, offset, tipo), com o estado zerado quando o command buffer troca.
   A sincronização e o toque continuam por draw.
3. **`views` sem zerar** o que vai ser escrito em seguida, se o código provar que todo elemento é escrito.
4. **Constantes de reescala só quando mudam** no worker, com o mesmo cuidado da troca de command buffer e de layout.
5. **Contador ID-0 (só estatística):** dos lotes de `InnerInvalidation`, quantos não mudam nada em nenhum cache
   (nenhuma imagem na faixa, páginas de buffer já marcadas como modificadas pela CPU e não pela GPU, nenhum shader,
   nenhuma query), separando lotes de `FlushCaching` e de upload inline. Decide o item ID de 18.3.

**O que não muda:** o que cada draw desenha; sincronização, marcas e queries por draw. **Derrubaria:** diferença na
linha `Draw shortcuts`; imagem diferente com `on` e igual com `off`.

### 18.3 Na fila, depois das medidas do Windows

| Item | Ideia | Teto por quadro (hipótese) |
| --- | --- | --- |
| ID | invalidação que não acha nada não pega as duas travas: mapa de interesse por página na frente dos caches | ~3,5 ms (`FlushCaching` 1,7; uploads inline ~1,8) |
| UM-2 | uniforme ligado direto da memória do jogo | ~2,4 ms, mais parte de ID |
| DS | descritores por taxa de mudança: uniformes num set com offset dinâmico, texturas e storage em sets guardados por chave (generaliza DT, 12) | trás ~1,5 ms; worker ~2,5 ms |
| RT | `UpdateRenderTargets` sem repreparar alvos iguais quando nada mais foi modificado | ~0,7 ms |
| P2 | metade de texturas e metade de buffers do draw em paralelo (uma thread auxiliar por draw); pede desenho de contrato: o scheduler não aceita registro de duas threads | ~6 ms |

### 18.4 Relato: cortes locais 1 (codador, 2026-11-16; `2d2c5df8..HEAD`)

```text
Item: 18.2 itens 1, 2, 4 e 5; item 3 não feito. Commits: `49b36f7a`, `284ec803`, `79ec1ed1`, `b61d8ece`, `a36f72b9`, `ad366d99` + este (docs).
Harnesses: frame-stats 194 casos/140.321 asserções (O2, TSan, ASan); policy-harness 78 casos, todas as seleções; pipeline-key 2 casos/3.753 (O2, ASan); memory-tracker 37 casos (+1); back-stats 24 casos, 1 falha de base (PrepareCounter).
Mutações: 28 (draw-shortcuts) + 5 (policy) + 11 (pipeline-key) + 2 (memory-tracker) derrubadas, controles 0.
msvc-check: 28 arquivos, 0 achados.
Não compilou na nuvem: vk_pipeline_cache.cpp, vk_rasterizer.cpp, vk_graphics_pipeline.cpp, vk_buffer_cache.cpp, vk_scheduler.cpp, buffer_cache.h e texture_cache.h (templates), back_thread_stats.cpp, shader_cache.cpp (só o msvc-check).
Só o Windows confirma: zero em `differed` na linha `Draw shortcuts` com `EDEN_BACK_THREAD_STATS=3` (ou `descriptors`), imagem igual com `draw_shortcuts=off`, o custo (A/B devido).
Custo esperado: caminho por draw tocado em todos os jogos: `CurrentGraphicsPipeline` (menos), `BindIndexBuffer` e `ConfigureDraw` (menos); a terceira tabela suja custa uma carga e uma escrita por escrita de registrador; medida falta.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega; item 3 por falta de prova.
```

- Linhas (grupo `descriptors` e `held`, nível completo): `Draw shortcuts (draw-path-plan 18.2): pipeline key {n}/s taken, {d} differed; index bind {n}/s taken, {d} differed; rescaling push {n}/s taken, {d} differed (a difference is a defect: the old result was used)` e `Quiet invalidations (ID-0): flush caching batches {n}/s, quiet {p}%; first cache with something: image {n}/s, buffer armed {n}/s, buffer GPU-modified {n}/s, shader {n}/s, query {n}/s; inline upload invalidations {n}/s, quiet {p}%; first cache with something: (as before)`. Erros: `[DrawShortcuts] pipeline key|index bind|rescaling push: ...` (8 primeiros, depois potências de dois).
- Item 1: lista de registradores em `pipeline_key_registers.h` (derivada de `FixedPipelineState::Refresh` linha a linha, com as estruturas inteiras e os três subblocos; os flags `VertexInput`, `ViewportSwizzles`, `Blending` não são usados pelo atalho). Terceira tabela suja (`Maxwell3D::DirtyState::Tables` 2 para 3), flag `Vulkan::Dirty::PipelineKey`; `InvalidateState` (troca de canal) marca tudo. Comparados por valor: topologia do draw, `engine_state`, `Settings::values.use_squashed_iterated_blend`, o motor 3D (endereço), os 6 hashes de `RefreshStages`, e `key_reusable` (cai quando o draw volta sem pipeline). `DynamicFeatures` só muda no construtor.
- Itens 2 e 4: a decisão é da thread que grava, em `Scheduler::State` (zerado em `InvalidateState`, que cada submissão e cada `blit_image` chamam); o worker só lê um bool capturado. Desvio do texto "no worker": não há estado compartilhado. Binds de índice fora do caminho (quad, nulo) esquecem o estado. A auto-checagem mantém uma sombra só do worker (`WorkerShadow`, zerada em `AllocateWorkerCommandBuffer`); não vê pushes de `blit_image` (cobertos por `InvalidateState`).
- Item 5: imagem "algo" = imagem na faixa ainda sem `CpuModified`; buffer = registrado e (GPU escreveu | página não CPU-modificada e não untracked | bit CachedCPU); shader = entrada nas páginas (rejeições não consultadas); query = query no cache. Upload inline só com `EDEN_INLINE_DEFER` fora. Consultas novas: `WordManager::IsCpuWriteQuiet`, `BufferCache::ClassifyWrite`, `TextureCache::WriteMemoryWouldMark`, `ShaderCache::AnyEntryOnPages`, `QueryCacheBase::AnyQueryIn`.
- Item 3 (não feito): `vk_graphics_pipeline.cpp` `views.clear(); views.resize(num_image_elements)` (~524) zera, e `add_compact_block` soma `view_count += count` sem escrever os elementos (~946; `compact_texture_table.h` "left as they were"): os intervalos de blocos compactos sem expansão só são definidos pelo zero; sem prova de que nenhum leitor os vê, e sem alocador de inicialização por omissão o `resize` zera de qualquer forma.
- Novo `tools/pipeline-key-harness` (o teste inclui `maxwell_3d.h`, que pede fmt 10; o policy-harness usa o fmt do sistema). Trechos de `code-index.md` encurtados para caber no teto: linhas de `dispatch.h`, `translation_revision.h`, `degradation.h`, `operands.h`, `native_shader_captured.cpp`, `host_shader_caps.h`, `scratch_collision.h`, `pipeline_cache_owner.h` e duas de ferramentas do `native-lowering-diff`.
- `windows-pending.md` não recebeu a linha desta rodada: o doc está no teto (32 KiB); o que a rodada precisa mostrar está no bloco acima.

## 19. Rodada dos tetos (planejador, 2026-11-16; `dev` `8ed8b124`; `logs/2026-11-16-tetos-8ed8b12/`; uma partida de cada, capturas do usuário, ruído de ±1 FPS)

| Ocarina, sacada, sem estatísticas | FPS | Quadro |
| --- | --- | --- |
| padrões antigos (`drain`, `lock`, atalhos desligados) | 23 | 43,1 ms |
| padrões novos | 24 | 42,4 ms |
| `diag_skip=draw-calls` e `=draws` (o mesmo nos dois, relato do usuário) | 30 | 33,3 ms |
| `diag_skip=draws-dispatches` | 35 | 27,8 ms |

FE na praça: 25 FPS (39,7 ms) nos padrões antigos, 28 (35,7 ms) nos novos; o jogo limita em 30.

Partida `055831` (nível completo, 16,8 FPS): MD responde 20,2 de 21,8 mil leituras/s sem dreno (faltas 1,6 mil/s,
1,4 mil por escritor sem faixa ou espera de host); `Draw shortcuts` 0 diferenças (chave 32,8 mil/s, índice 25,6
mil/s, reescala 37,2 mil/s de 51 mil draws/s); ID-0: 100,0% dos 60 mil lotes/s de `FlushCaching` e 98,7% das 177
mil invalidações/s de upload inline não mudam nada; esperas de GPU fora da trás 234 ms/s (fence 177, `Finish` 57);
frente esperando a trás 468 ms/s em 5,1 mil drenos/s; trás ociosa 25,8%; frente esperando o jogo 0.

**Leitura:**
- **O preparo do draw na trás não está no caminho crítico.** Tirar só a chamada de draw dá o mesmo que tirar o draw
  inteiro. **Retirada:** a parede P2 de 16 ("trabalho da trás de 32 para 14 ms") e a rota de 17 e 18.3 por cortes
  no draw (DS, RT, metades em paralelo, uniforme direto) não compram quadro nesta cena; ficam como economia de CPU.
- **A placa executando os draws custa ~9 ms do quadro** (43 → 33): o quadro espera a placa de forma síncrona,
  ~11 vezes (P3 de 16, maior do que eu tinha estimado). A causa provável é o jogo desenhar por listas que a GPU
  escreve: a frente precisa ler de volta o que o compute produziu para saber o que desenhar (hipótese).
- **Os dispatches custam ~5,5 ms** (33 → 28).
- **O piso é 27,8 ms (36 FPS) com todo o trabalho de GPU fora.** É frente, trás sem draw e jogo; a rodada não diz
  qual. Com o piso acima de 16,6 ms, **60 FPS nesta cena não saem só do caminho de GPU**.
- **MD funciona e rendeu ~1 FPS:** a espera total da frente não caiu, porque os pontos de sincronização que
  sobraram (acquire de semáforo, 1,9 mil/s) esperam o mesmo trabalho da trás.
- **UM-1:** uniforme rápido elegível em 82,3% dos bindings; o risco de H3 de 15,5% é quase todo colisão da tabela
  (4.451 páginas por quadro), então H3 segue sem resposta. Vértice 83,7%, índice 97,0%, storage nativo 1,1%.

**O que vale agora:** (1) ID, certo pelo ID-0, que também tira trava das threads do jogo; (2) saber o que compõe o
piso: partidas `diag_skip` com estatísticas no nível 1 e contadores na thread do jogo (leituras de relógio e de
memória pelo caminho lento); (3) as esperas síncronas da placa (P3).

### 19.1 Relato: `guest_counter_read` e contadores dos callbacks (codador, 2026-11-16; `3bd959db..HEAD`)

```text
Item: 19 (2) e relógio do jogo. Commits: `98cd520f`, `10124605`, `a3b3880d`, `fd569cc6`, `818de049` + este (docs).
Harnesses: policy 82 casos/1.297; wall-clock 3/1.400.004; back-stats 26, 1 falha de base (PrepareCounter, igual a `3bd959db`).
Mutações: 31 derrubadas (policy 10, back-stats 16, wall-clock 5), controles 0.
msvc-check: 16 file(s): 14 checked, 0 partial, 2 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `arm_dynarmic_64.cpp`, `dynarmic_cp15.cpp`; `core_timing.cpp` (caso novo incluso) e `gpu.cpp` só no build integrado.
Só o Windows confirma: sem anomalia de tempo com `plain`; a linha com números; A/B contra `fenced`.
Custo esperado: `plain` tira os dois `lfence` (nuvem, 1 rodada: 24,3 para 13,4 ns por leitura); estatísticas ligadas: um `lock add` por callback.
Lacunas locais decididas: `CoreTiming::GetGuestClockTicks` à parte (SVC e serviços usam `GetClockTicks`); só callbacks de 64 bits; 128 bits contam 2; exclusivas contam como escrita lenta.
Parei por: fim da entrega.
```

- Linha (nível 1, grupo `perf`, depois de `Held write answers`): `Guest callbacks by core (draw-path-plan 19): core 0: counter reads {}/s, slow reads {}/s (cached pages {}/s, of them GPU-modified {}/s), slow writes {}/s, SVCs {}/s; core 1: ...; other threads: ...`. Onde: `arm_dynarmic_64.cpp` (`GetCNTPCT`, `MemoryRead*`, `MemoryWrite*`, `CallSVC`), `Memory::HandleRasterizerDownload`, `GPU::Impl::OnCPURead` (achou o que despejar). Desligado: uma carga e um desvio. "other threads" fica em 0.
- Leitura lenta com fastmem (verificado): `memory.cpp:482-488` tira `Read` e `Write` da arena de **toda** página em cache (`use_reactive_flushing`, `settings.h:596`), não só a da GPU; `memory.cpp:510`, `page_table.h:103,112` a marcam sem ponteiro; a falta vai ao callback e, com `recompile_on_fastmem_failure` (`config.h:272`, padrão), `emit_x64_memory.cpp.inc:62-76` recompila a instrução sem fastmem; ela usa a tabela de páginas (`arm_dynarmic_64.cpp:229`), acha ponteiro nulo e chama o callback sempre. Hipótese: quase todas são de página em cache sem escrita da GPU.
