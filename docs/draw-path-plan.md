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
| E2a | escritas do jogo: a resposta "segurada" sem a trava dos caches | protótipo `entregue` como experimento com padrão `lock` (11.3; falta MSVC e o A/B no FE); desenho ainda sem revisor; medida por núcleo `entregue` (11.2) | 11 |
| DT | arrays de tabela de textura em descriptor set próprio, guardado por array | `em desenho` (rascunho para o revisor) | 12 |
| GW | medida: esperas de GPU fora da trás por origem e leituras do jogo que esperam a GPU | `entregue` (13.1; falta MSVC e a partida) | 13 |
| MD | leituras de memória de macro sem o dreno (desenho próprio) | `em desenho` (rascunho para o revisor em 14); simulação MD-0 `entregue` (14.2; falta MSVC e a partida); a seguir o protótipo com padrão `drain` | 14 |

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

### 7.4 Perfis de CPU sem estatísticas: o alvo muda (planejador, 2026-11-15; `dev` `dbbc07c`; `logs/2026-11-15-perfis-dbbc07c/`)

Grau: medido, um perfil de ~20,7 s por jogo, sem estatísticas (`131625` FE na praça, `off`; `132327` Ocarina na
sacada, `cut`, que é o que desenha a folhagem), mais uma partida de cada com o nível completo (`132927`, `132809`).
O perfil só vê CPU amostrada: espera bloqueada não aparece nele, aparece nas linhas de estatística. Do usuário: o nível
completo custa 6 a 7 FPS no Ocarina e 2 no FE; numa máquina mais forte (5800X3D, 9070 XT) o ponto lento da praça fica
no mesmo FPS (relato, sem partida guardada).

| Thread, % de um núcleo | FE, praça | Ocarina, sacada |
| --- | --- | --- |
| trás (`GPUBack`) | 72 (4% disso é o laço vazio) | 77 (17% disso é o laço vazio) |
| jogo, `CPUCore_0` | 57 (75% JIT; ~4,5% disputando trava) | **93** (64% JIT; ~14,5% lendo o relógio; ~10% lendo memória em cache da GPU) |
| frente (`GPU`) | 29 (24% disso girando no dreno) | 56 (55% disso girando no dreno) |
| worker do Vulkan | 26 (driver) | 23 |
| draws, parcela da trás | 60% | 41% (compute 15%) |

- **Nenhuma thread está saturada no FE**, e a trás tem folga nos dois. O quadro não é limitado só pelo trabalho da
  trás: cortar µs por draw rende menos que 7.3 supunha enquanto a cadeia esperar por outra coisa.
- **FE: as threads do jogo esperam a trava dos caches.** Linha `Cache locks` (`132927`): `OnCPUWrite` 146 mil
  aquisições/s, **751 ms/s esperando** (5,1 µs cada, a ordem de um draw); a trás segura a trava dos draws 40% do
  tempo; 100 mil escritas seguradas/s, 97% em página que o núcleo já segurava. No perfil: `CPUCore_0` em
  `RtlpAcquireSRWLockExclusiveContended`/`RtlBackoff`, e a trás acordando quem espera a cada `unlock`
  (`NtAlertThreadByThreadIdEx`, 2,7% da trás). É o item E2 de `perf-ledger.md` 8.4 (~44 ms por quadro, igual a hoje),
  nunca atacado; o Lichii o resolve (`perf-ledger.md` 6, item 8: `a34e72fe`, `e423d1bd`, `c737012e`). Espera por troca
  de thread do sistema pouco depende da CPU: casa com o relato da máquina mais forte (hipótese).
- **Ocarina: a thread principal do jogo é a mais ocupada (93%)** e gasta ~25% disso em chamadas do emulador: lê o
  relógio (`GetCNTPCT`, milhões de vezes por segundo: laço de espera do jogo, hipótese) e lê palavras em página de
  cache da GPU pelo caminho lento (`Read32` → `HandleRasterizerDownload`). `Cache locks` (`132809`): `OnCPUWrite`
  101 ms/s e "other" 145 ms/s de espera.
- **O que os perfis tiram de 7.3:** os tempos por draw com estatísticas estavam inflados; sem elas o draw do Ocarina é
  ~32% do tempo de parede da trás e o do FE ~43%. As cópias da tabela de ~1.010 elementos do FE aparecem como
  `memcpy` em `PushImageDescriptors` (5,1% da trás) e em `ConfigureDraw` (2,4%).

**Ordem revista:** (1) FE e Ocarina: escritas e leituras do jogo sem a trava dos caches quando a página não precisa
dela (E2; porte do Lichii conferido contra o caminho de escritas seguradas daqui); (2) Ocarina: o que a thread
principal espera em laço e por que a leitura cai no caminho lento; (3) cópias da tabela do FE; (4) o resto de 7.3
(handlers `0x6c3`/`0x556`, tradução do endereço dos uniformes); DP2 continua adiado.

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
| 3 | UC: uniformes por comando sem o lote de invalidação por draw | Ocarina e FE: parte dos ~8 ms do complexo | contrato (coerência do cache de buffers) | `aberto`; primeiro medir quanto do complexo é cada parte |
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

### 11.3 Relato: protótipo de E2a (codador, 2026-11-15; `724d0e8b..21212136`)

```text
Item: E2a (11). Commits: `724d0e8b..21212136` (5 código; este relato em commit próprio). Relato: `draw-path-plan.md` 11.3.
Harnesses (todos os builds e ordens do `run.sh`; base entre parênteses):
  gpu-written-lists-harness: 42 casos / 13.012.047 asserções (base 40 / 13.004.027), -O2 e ASan, 3 ordens; os 11 casos de
    `cache_hooks.cpp` verdes (a base não compilava: ver abaixo).
  memory-tracker-harness: 36 casos / 115.067.785 asserções (base 32 / 90.298), -O2, ASan+UBSan; TSan só no caso
    `[held-mirror-tsan]`: 1 caso / 5.253 asserções, sem aviso do TSan.
  policy-harness: 72 casos puros / 1.044 asserções (base 69), -O2 e ASan, 3 ordens, mais os processos isolados.
  storage-cache-harness: 33 casos (base 32), opt e ASan, stats off/on/verify × 3 ordens: 18 execuções verdes.
  back-stats-harness: 19 casos / 667 asserções (base 18 / 643), -O2 e ASan, 3 ordens; 1 asserção falha, a da base
    (`PrepareCounter ... outside the level (basic)`). command-list-harness: não compila na base; não rodado.
Mutações: 50 novas, 50 derrubadas por asserção; controles sem mutação: 0 de 11 (gpu-written), 0 de 36 (memory-tracker, dois
  grupos), 0 de 33 (storage-cache), 0 de 74 isolados (policy), 0 de 19 (back-stats, sem o caso `perf-report` da base).
  Por harness: gpu_written_pages.h 7; policy 5 + 7 (`held_write_answer.h`); word_manager.h 8 + held_write_mirror.h 10;
  ChangeRegister real 5; RegisterGpuWrittenListPages real 3; linha do back-stats 5. As 10 mutações antigas de
  `gpu_written_lists` e `vk_pipeline_cache` continuam derrubadas (os textos dos testes mudaram); as outras ~150 do
  policy-harness não foram repetidas. A mutação "leitura do espelho em modo `lock`" é `hwa-mirror-read-in-lock-mode`.
msvc-check (`origin/dev`): 20 file(s): 20 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)
  `--all-lines -- vk_buffer_cache.cpp vk_rasterizer.cpp`: 2 file(s): 2 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)
  (o `origin/dev` já andou por commits só de docs; a base do trabalho é `724d0e8b...
Não compilou na nuvem: `core/memory.cpp` (o msvc-check o analisou), `video_core/gpu.cpp`, `renderer_vulkan/vk_rasterizer.cpp`
  (a consulta e o `verify`), o bloco do construtor de `buffer_cache.h` e `HeldWriteAnswerLocked`; `ChangeRegister` e
  `RegisterGpuWrittenListPages` rodam nos harnesses, extraídos.
Só o Windows confirma: `[Policy] effective` termina com `held_write_answer=lock` (padrão) e, com a chave, `=mirror`; a linha
  `[HeldWriteAnswer]` do construtor; `Held write answers` no nível completo; com `verify`, divergências perto de zero;
  `Cache locks: OnCPUWrite` cai pela parcela segurada; o movimento do FE não fica irregular.
Custo esperado (padrão `lock`): por escrita do convidado, uma leitura de `held_mirror_policy` (membro const) e a mesma
  comparação de `last_address` de antes, a consulta não é chamada; por palavra mutada do tracker, um teste de ponteiro nulo
  (`ChangeRegionState`, `ForEachModifiedRange`, `FlushCachedWrites`); em `ChangeRegister` e `RegisterGpuWrittenListPages`,
  um teste de `unique_ptr` nulo. Nenhum objeto é criado. Nada medido no jogo.
Lacunas locais decididas: ver as linhas abaixo.
Parei por: fim da entrega.
```

Linhas novas (texto exato):

- `[Policy] effective ...` termina com `, held_write_answer=lock (origin: default; compat; boundary: process)` e, com `EDEN_POLICY=held_write_answer=mirror`,
  `, held_write_answer=mirror (origin: EDEN_POLICY; experimental: experiment: a held answer comes from a lock-free page bitmap, not from the buffer cache lock; A/B against lock owed before main; boundary: process)`.
- Construtor do cache de buffers, só com `mirror` e Vulkan: `[HeldWriteAnswer] held_write_answer=mirror: a guest write whose 4 KiB pages all carry a bit of the lock-free mirror (GPU-modified, registered, not a list page) is answered held without the buffer cache lock; anything else takes the lock (docs/draw-path-plan.md 11)`.
- Nível completo, grupo `held`, depois de `Lock waits by guest core`: `Held write answers (11.3; held_write_answer=mirror): held by the mirror without the lock {:.0f}/s; verify: {:.0f} checks/s under the lock, {} disagreements in this window, {} in the process`.
- Com `verify` (até 16 por sessão): `[HeldWriteAnswer] the mirror said held at {:#x} ({} bytes) and the locked question says not (registered and GPU-modified); {} in this session`.

**Onde o espelho liga e desliga** (`word_manager.h` é o ponto único: toda mutação das palavras GPU e Untracked passa por três funções dele):

| Efeito | Onde | Quem chega lá |
| --- | --- | --- |
| liga (página não Untracked, registrada, fora de lista) | `WordManager::ChangeRegionState` (GPU, enable) | `MarkRegionAsGpuModified`: `MarkWrittenBuffer`, `DMACopy` |
| desliga | `ChangeRegionState` (GPU, disable) | `UnmarkRegionAsGpuModified` (sem chamador em `buffer_cache.h`; testado) |
| desliga | `ChangeRegionState` (CPU ou CachedCPU, enable: marca Untracked) | `MarkRegionAsCpuModified` (`WriteMemory`, o fim de um buffer), `CachedCpuWrite` |
| desliga | `WordManager::ForEachModifiedRange` (GPU, clear) | `ForEachDownloadRange` com `clear`, `ForEachDownloadRangeAndClear` |
| desliga | `WordManager::FlushCachedWrites` (os bits em cache viram Untracked) | `MemoryTracker::FlushCachedWrites` |
| desliga e tira a elegibilidade | `HeldWriteMirror::Unregistered` | `BufferCache::ChangeRegister<false>` |
| torna elegível, sem ligar bit | `HeldWriteMirror::Registered` | `ChangeRegister<true>` |
| desliga e nunca mais liga | `HeldWriteMirror::ListPages` | `BufferCache::RegisterGpuWrittenListPages` |

- **Como nenhum caminho passa ao largo:** os testes mexem em todas as funções públicas do tracker numa sequência aleatória
  (`MemoryTracker mirror: random marks ...`, 4 sementes × 6.000 passos) e conferem a cada passo, em cada página, "bit ⇒ o
  tracker diz GPU-modificada, registrada, fora de lista", e que `AllHeld` implica a resposta travada; as 8 mutações de
  `word_manager.h` (uma por ponto da tabela) e as 10 de `held_write_mirror.h` são derrubadas. Não ligar o espelho ao limpar
  no download, ao tirar o registro e numa página de lista, exigir só a primeira página e ler o espelho em modo `lock`: derrubadas.
- **Desvio de 11 (item 2):** a resposta do tracker é o bit GPU **com o bit Untracked tirado** (`IsRegionModified(GPU)` faz
  `mask &= ~untracked`); o bit GPU não é só ligado por `MarkRegionAsGpuModified` e limpo pelas três funções: um
  `MarkRegionAsCpuModified` (por exemplo `WriteMemory` depois de `IsRegionGpuModified`) ou um `CachedCpuWrite` esconde o bit GPU
  sem limpá-lo, e a resposta passa a "não". O espelho segue a resposta, não o bit: desliga nesses pontos (linhas 3 e 5 da
  tabela). Quando o Untracked é limpo e o bit GPU reaparece, o espelho fica desligado (não afirma nada).
- **Lacunas decididas:** três mapas de bits (`allowed`, `listed`, `held`; 1,5 MiB, criados só com `mirror` e fora do OpenGL):
  o filtro "registrada e fora de lista" é aplicado ao ligar, em palavras, no próprio espelho; uma página com bit GPU velho
  que fica registrada depois não liga (conservador). A consulta devolve três valores (`NoMirror`, `NotCovered`, `Covered`):
  num renderizador sem espelho a escrita é planejada como em `lock` (`last_address` continua). A decisão da thread do jogo é
  `PlanHeldWrite` (puro, `video_core/held_write_answer.h`), para o teste de "sem leitura em `lock`". O acerto do espelho soma
  também em `cpu_write_held` (com `Enabled()`), e a linha nova é separada de `Guest CPU writes to cached pages` (nível
  completo, não básica, mas deixada intacta). `verify` é `mode == 2` (`VerifyHeldMirror`); a trava do `verify` conta no balde
  `other_locks`. Em `memory.cpp`, `address == 0` ou `size == 0` com `mirror` vão à trava, como antes ao `OnCPUWrite`.
- **Surpresa:** `tools/gpu-written-lists-harness/cache_hooks.cpp` não compilava na base (`DownloadMemory` do substituto
  devolvia `void`, o real devolve `u64`); o conserto (o substituto devolve os bytes) está no commit do espelho no cache de
  buffers, porque `RegisterGpuWrittenListPages` é extraído por esse harness.
- **Não provado:** o TSan não tem mutação que o derrube (`GpuWrittenPages` é atômico; uma versão não atômica não foi
  construída); `CACHING_PAGESIZE` de 4 KiB (`YUZU_LEGACY`) não foi exercitado; a corrida do item 4 (a trás limpa o bit entre
  a leitura e o `Collect`) só o `verify` no Windows vê. `docs/code-index.md` estava a 43 bytes do teto: as linhas novas
  couberam encurtando a prosa de quatro entradas vizinhas (`binding_memo.h`, `compute_storage_mask.h`, `table_entry.h`,
  `gpu_written_registry.h`), sem tirar caminho.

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

## 13. Esperas de GPU por origem: medida (planejador, 2026-11-15; classe localizada, só estatística)

**Por quê.** `Wait(tick) on other threads` soma 181 ms/s no FE (127/s, 1,4 ms cada) e 204 ms/s no Ocarina (312/s):
8,5 e 11 ms por quadro de threads fora da trás paradas à espera da GPU do host. Espera de ida e volta de GPU não
depende da CPU (casa com o relato da máquina mais forte, hipótese), mas o contador mistura origens de natureza
diferente: a apresentação (thread própria, fora da cadeia), a espera de fence da frente, o download do cache de
buffers. E a thread do jogo que lê dado da GPU e espera a operação síncrona (`GPU::Impl::OnCPURead`,
`WaitForSyncOperation`) não é contada em lugar nenhum.

**Linha nova, nível completo, depois de `Back thread waits`:** (a) `Wait(tick)` fora da trás por origem: fence
(`InnerFence::Wait`), apresentação (`vk_swapchain.cpp`), runtime do cache de buffers (`BufferCacheRuntime::Wait`),
outras; contagem e microssegundos por segundo de cada; (b) threads do jogo em `WaitForSyncOperation`, por núcleo
(e "outras threads"), contagem e microssegundos por segundo, separando a leitura (`OnCPURead`) das outras chamadas.
As linhas existentes e os seus números não mudam. A sonda só roda quando a linha é impressa (`BackStats::Probes`).
A origem chega ao cronômetro por nota da própria thread, como em 11.2, sem mudar assinatura fora das estatísticas.
Pare se a origem exigir estado lido de outra thread.

**O que decide:** se a espera é quase toda da apresentação, a pista cai; se é fence ou leitura do jogo, o item seguinte
é cortar idas e voltas (14).

### 13.1 Relato: GW (codador, 2026-11-15; `4073a3a1..35cdf38a`)

```text
Item: GW (13). Commits: `4073a3a1..35cdf38a` (3 commits, o puro, a origem do `Wait(tick)`, as esperas de sync). Relato: `draw-path-plan.md` 13.1.
Harnesses: frame-stats-harness: 136 casos / 6.523 asserções (base 122 / 6.359), -O2, TSan e ASan+UBSan, 4 casos novos (`[gpu-wait-origins]`);
  back-stats-harness: 23 casos / 759 asserções (-O2 e ASan, 3 ordens; 1 falha, a da base `PrepareCounter ... outside the level (basic)`; base 19 / 667),
  3 casos novos. command-list-harness: não compila na base; `gpu_split.cpp` está nele, `gpu.cpp` e os `vk_*` não.
Mutações: 29 de 29 derrubadas por asserção (15 em `gpu_wait_origins.h`, 10 nos timers de `back_thread_stats.h`, 4 na linha); controles sem mutação:
  0 de 4 (frame-stats), 0 de 23 (back-stats, sem o caso `perf-report` da base).
msvc-check (`origin/dev`): 16 file(s): 15 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)
  (lote inteiro, com MD-0; not checked: `vk_swapchain.cpp`, falta `vulkan/vk_enum_string_helper.h`).
Não compilou na nuvem: `gpu.cpp` (o `msvc-check` o analisou), `vk_swapchain.cpp` (não analisado).
Só o Windows confirma: a linha no nível completo; as quatro origens somam `Wait(tick) on other threads` (dentro do ruído de uma janela); a apresentação
  aparece como `presentation`, não como `other`.
Custo esperado (linha desligada): em `Scheduler::Wait` (tick > 0) um teste de bit e a leitura de `is_draw_thread`, mais um teste de bit na entrada e outro na
  saída de cada escopo de origem; em `WaitForSyncOperation` um teste de bit e duas leituras de variável da thread. Nada por draw, report ou dispatch.
  Ligada: dois carimbos por espera. Nada medido no jogo.
Lacunas locais decididas: grupo `held` (o `NoteGuestCore` já liga por ele; `perf` faria o nível básico pagar); escopos em `InnerFence::Wait`,
  `BufferCacheRuntime::Wait` e `Swapchain::AcquireNextImage`; a leitura é o `SyncReadScope` em volta do `WaitForSyncOperation` de `OnCPURead`; as outras
  chamadas de `Scheduler::Wait` (descritores, `multi_range_buffer`, `Finish`) caem em `other`.
Parei por: fim da entrega.
```

- **Texto exato** (nível completo, grupo `held`, logo depois de `Back thread waits`): `GPU waits off the back thread by origin (GW, draw-path-plan 13): Wait(tick) on other threads: fence (InnerFence::Wait) {:.1f}/s {:.0f} us/s, presentation (vk_swapchain.cpp) {..}, buffer cache runtime (BufferCacheRuntime::Wait) {..}, other {..}; guest threads in WaitForSyncOperation (OnCPURead | other callers), by guest core: core 0 {:.1f}/s {:.0f} us/s | {:.1f}/s {:.0f} us/s; core 1 ...; core 3 ...; other threads ...`
- **Limite declarado:** o núcleo das esperas de sync é o último anotado por `NoteGuestCore`; uma thread que nunca anotou (`WaitForIdle`, `WaitForComposite`, threads do host) cai em `other threads`. Nada contradisse 13; a origem não exigiu estado de outra thread.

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

### 14.2 Relato: MD-0 (codador, 2026-11-15; `4d61af56..4073a3a1`)

```text
Item: MD-0 (14.1). Commits: `4d61af56..4073a3a1` (3 commits: simulação pura, mapa método 3D -> escrita, fiação e linha). Relato: `draw-path-plan.md` 14.2.
Harnesses: frame-stats-harness: 136 casos / 6.523 asserções (base 122 / 6.359), -O2, TSan e ASan+UBSan, 10 casos novos (`[macro-read-sim]`);
  cq-harness: `fsn` 4 casos / 138 asserções (novo), -O2 e ASan, 3 ordens; os outros binários verdes e inalterados; back-stats-harness: 23 casos / 759
  asserções (1 falha, a da base; base 19 / 667), 1 caso novo da linha. command-list-harness: não compila na base; `FrontCallMultiMethod`,
  `FrontRunMacro` e `gpu_split.cpp` estão nele, então o `extract.py` ganhou um stub de `NoteSentMethod`; os erros restantes são os da base.
Mutações: 47 de 47 derrubadas por asserção (32 em `macro_read_sim.h`, 11 em `front_sim_note.h`, 4 na linha); controles sem mutação: 0 de 10, 0 de 4, 0 de 23
  (back-stats, sem o caso `perf-report` da base). Incluem ordem das razões, foto não refeita, encaminhável com palavra descoberta, colisão ignorada, draw e
  adiada trocados e `>=` no lugar de `>`.
msvc-check (`origin/dev`): 16 file(s): 15 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)
  (lote inteiro, com GW; not checked: `vk_swapchain.cpp`).
Não compilou na nuvem: `gpu_split.cpp`, `maxwell_3d.cpp` (os dois analisados pelo `msvc-check`).
Só o Windows confirma: a linha no nível completo e `[MacroReadSim]` no log; `no snapshot` não domina por causa das 16.384 células de página; no Ocarina,
  acerto sem e com draw (14.1).
Custo esperado (linha desligada): um teste de ponteiro por `Defer`, por entrada de `Method`/`MacroWrite`/`MultiMethod`, por entrada 3D enviada, por macro e
  por leitura de memória; nenhum objeto criado. Ligada: uma inserção por palavra de upload (400 a 530 mil/s) e ~2 MB. Nada medido no jogo.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Texto exato** (nível completo, grupo `engine`, logo depois de `Front macro writes`): `Macro memory read simulation (MD-0, draw-path-plan 14.1; every read still drains): reads {}/s, {:.1f} words each; pages with a snapshot {} ({} replaced by another page); first reason that holds, per s: no snapshot {}/s, unranged writer since {}/s, compute dispatch since {}/s, table collision {}/s, noted write that is not an upload over all the words {}/s, forwardable {}/s, hit {}/s; hits by what was sent since the snapshot: draw+deferred {}/s, draw only {}/s, deferred only {}/s, neither {}/s; forwardable: draw+deferred {}/s, draw only {}/s, deferred only {}/s, neither {}/s; noted per s: upload words {}/s, reports {}/s`. No início da divisão, `[MacroReadSim] the front simulates its macro memory reads (docs/draw-path-plan.md 14.1); every read still drains`.
- **Desvios do texto de 14.1:** (1) a posição é lida **depois** do `Commit` da entrada: lida antes, um evento logo depois da foto teria a posição da foto e `>` o perderia. (2) `SwitchEngine` não basta para os outros motores: uma leitura de macro sem escrita não troca de motor de volta, e um dispatch depois dela passaria sem nota; a anotação é por entrada (`NoteOtherEngineEntry`) e `SwitchEngine` só diz a classe (`engine_registry`; motor não registrado = sem faixa). (3) as três `Defer` do fim de macro do 3D usam `DeferClassified` (o draw foi anotado ao ser enviado; `ClearNativeFailures` não toca memória); sem isso toda macro contaria uma adiada.
- **Lacunas locais:** 65.536 células de escrita mapeadas direto (chave endereço/4) e 16.384 de foto por página (a troca de página perde a foto e conta em `replaced`); leitura não alinhada = colisão (depois de escritor sem faixa e dispatch); zero palavras = acerto; cada palavra usa a foto da sua página e as razões globais, a mais antiga das páginas lidas; sem apelidos nem canais separados; a simulação existe só com macros na frente e a linha impressa (`MaybeStart`) e zera no `Stop`. Um motor 3D sem `FrontRunsMacros()` manda por `split.Method` direto e não é anotado (lacuna só com dois canais 3D, um nativo e outro não).
- **Métodos 3D classificados** (executáveis de `IsMethodExecutable`; `front_sim_note.h`, testados um a um em `[front-sim-note]`): upload de palavra: `const_buffer.buffer[0..15]` (endereço do buffer + offset antes do incremento); report: `report_semaphore.query` (16 bytes; `ProcessQueryGet` escreve 4 ou 16 por `rasterizer->Query`); escritor sem faixa: `launch_dma`, `inline_data` (`upload_state`); draw (render target, storage, streamout): tudo o que o gerenciador de draws trata (`draw.begin/end`, buffers de vértice e índice, `draw_inline_index`, `inline_index_*`, `vertex_array_instance_*`, `draw_texture.src_y0`, `topology_override`, `clear_surface`); nada em memória do jogo: `wait_for_idle`, `fragment_barrier`, `tiled_cache_barrier`, `invalidate_texture_data_cache`, `sync_info`, `render_enable.mode`, `clear_report_value`, `bind_groups`, `shadow_ram_control`, `load_mme.*`, `falcon[4]`, raiz nativa. Outros motores: compute = dispatch; o resto, e motor desconhecido, = sem faixa.
- **Tabela de `Defer` e `DeferFunction`** (`DeferFunction` só embrulha `Defer` e não tem chamador em `src/` fora de `gpu_split.cpp`; `puller.cpp` `OnBack` chama `Defer` e cada chamador de `OnBack` está abaixo). "escreve" = escreve na memória do jogo; "descarrega" = cache baixa para ela; lido no código, grau verificado salvo o marcado:

| Onde | O que a função adiada faz | Memória do jogo |
| --- | --- | --- |
| `gpu_thread.cpp` `ThreadManager::StartThread` (ocioso) | `OnGpuThreadIdle`: `FlushCoalesced` (um `SignalFence` vazio), `FlushCommands` | nada direto (hipótese: o `SignalFence` não descarrega) |
| `gpu_thread.cpp` (lista enviada) | `InvalidateGPUCache`: aplica nos caches as escritas seguradas da CPU | nada |
| `gpu_thread.cpp` (tick) | `GPU::TickWork`: vazio | nada |
| `gpu_thread.cpp` (flush de região) | `RasterizerVulkan::FlushRegion` | descarrega (texturas e buffers) |
| `gpu_thread.cpp` (invalidação) | `RasterizerVulkan::OnCacheInvalidation` | nada |
| `gpu_thread.cpp` (fim de comando) | `SignalCommand`: sinaliza o fence do comando | nada |
| `dma_pusher.cpp` `DmaPusher::DispatchCalls` (fim da lista) | `FlushCommandsBatched`, `OnCommandListEnd` (`ReleaseFences(false)`) | descarrega (fence solto roda `PopAsyncFlushes`) |
| `dma_pusher.cpp` `DmaPusher::Step` (dados de macro ou inline) | `IsMemoryDirty` na faixa | nada |
| `control/scheduler.cpp` `Scheduler::BindChannel` | `GPU::BindChannel` | nada |
| `engines/maxwell_3d.cpp` `FrontRunMacro` (falha, draw pendente) | `ConsumeSink`, `DrawDeferred`, limpa falhas | draw já anotado (`DeferClassified`) |
| `engines/maxwell_3d.cpp` `FrontRunMacro` (só escritas) | `ClearNativeFailures` | nada (`DeferClassified`) |
| `engines/kepler_compute.cpp` `FrontRunMacro` (antes e depois) | `upload_state.FlushPartial` (e `ClearNativeFailures`) | escreve (fim de um upload inline de compute) |
| `engines/puller.cpp` `Puller::ProcessFenceActionMethod` (acquire) via `OnBack` | `ReleaseFences()` | descarrega (fences) |
| `engines/puller.cpp` `ProcessFenceActionMethod` (increment) | `SignalSyncPoint(id)`: fence com o syncpoint | descarrega ao soltar o fence |
| `engines/puller.cpp` `ProcessSemaphoreTriggerMethod` (`WriteLong`), `ProcessSemaphoreRelease` | `rasterizer->Query` | escreve (semáforo de 4 ou 16 bytes) |
| `engines/puller.cpp` `CallPullerMethod` `RefCnt` | `SignalReference` | descarrega (fence) |
| `engines/puller.cpp` `CallPullerMethod` `WaitForIdle`, `MemOpB` | `WaitForIdle` (barreira de host); `InvalidateGPUCache` | nada |

- `GpuSplit::TryCommandCapture` (`dma_pusher.cpp`, diagnóstico `CmdDiag`) não passa por `Defer`: só lê.
- **Para o mecanismo:** escrevem sem faixa anotada os semáforos do puller, o `FlushPartial` do compute e todo fence solto; a divisão por chamada adiada da linha mede o peso.
