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
| MD | leituras de memória de macro sem o dreno (desenho próprio) | padrão `snapshot` no `dev`; medido (19): 93% sem dreno, ~1 FPS no Ocarina, FE 25 → 28 junto com `mirror`; diff `bloqueado` (MD-B1); A/B devido | 14, 14.4, 19, 28.2 |
| ED | declaração do que cada entrada do anel escreve, como tabela única para MD, UM e barreiras | `aberto`; primeira versão: a tabela do relato de MD-0 (registro, 14.2) e as classes de 14 | 3.4 |
| FA | arena por quadro para os temporários por draw da trás | `aberto`; localizada, depois dos protótipos | 3.4 |
| CL1 | cortes locais 1 (`draw_shortcuts`) | medido (19): 0 diferenças; o preparo do draw é caminho crítico (21), ganho em quadro a medir no A/B | registro 18.2, 18.4; 19, 21 |
| GC | leitura de relógio do jogo sem as barreiras (`guest_counter_read`) e contadores dos callbacks por núcleo | medido (21): o núcleo 0 gira em espera, 8 milhões de leituras/s; A/B de `plain` contra `fenced` devido | 19.1, 21 |
| ID | invalidação que não muda nada sem as duas travas (`quiet_invalidations`) | medido (22): 0 divergências; trás −2,7 ms por quadro entre builds; A/B no mesmo build devido | 20.1, 20.4, 22 |
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional, ~1 ms no Ocarina, abaixo do portão (26.2); diffs `aprovado` | 24, 24.3, 25, 26, 26.2, 28 |
| C-3 | acquire respondido sem dreno e corte das listas estreitado | experimento `encerrado` (24 de 2.460 acquires/s); código `bloqueado` (C3-B1) | 27, 27.1, 28.2 |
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

## 20. Fila depois da rodada dos tetos (planejador, 2026-11-16)

O que 19 mudou: a ordem passa a ser guiada pelo piso de 27,8 ms e pelas esperas síncronas da placa, não pelo custo
do draw na trás. Os rótulos 16, 17 e 18 foram para o registro.

### 20.1 ID: invalidação quieta sem as travas (desenho fechado em 2026-11-16; classe contrato; revisão em lote)

**Problema (medido, 19):** 60 mil lotes/s de `FlushCaching` e 177 mil invalidações/s de upload inline pegam
`texture_cache.mutex` e `buffer_cache.mutex` e não mudam nada.

**Mecanismo:** um mapa de bits atômico, 1 bit por página de dispositivo, "invalidar esta página não faz nada".
`RasterizerVulkan::InnerInvalidation` e a invalidação de `AccelerateInlineToMemory` consultam o mapa antes das
travas; todas as páginas com o bit: voltam sem travar. Senão, o caminho de hoje, e no fim ligam o bit das páginas
que a classificação de ID-0 (já sob as travas) deu como quietas. **Todo ponto que arma uma página desliga o bit
antes de ler a memória do jogo para a cópia do cache:** registro de buffer, sincronização que limpa a marca de CPU,
marca de escrita da GPU, registro e rastreio de imagem, registro de shader, registro de query. Escrita do jogo só
deixa a página mais quieta.

**Ordem que garante (a conferir na revisão):** quem escreve a memória e depois lê o bit, contra quem desliga o bit
e depois lê a memória: pelo menos um vê o outro. **Conferência:** com estatísticas completas, o atalho também roda
a classificação sob as travas e conta divergência. **Risco:** ponto de armar esquecido é dado velho em silêncio; a
lista sai das quatro consultas de ID-0, e a conferência é o que a prova em jogo.

**Ganho esperado:** ~3,5 ms por quadro de CPU da trás e 240 mil aquisições de trava por segundo a menos, que as
threads do jogo também disputam. A trás ocupada é caminho crítico (21), então conta em quadro (hipótese até medir).

## 23. As esperas da placa e as escritas de registrador, por dentro (planejador, 2026-11-16; levantamento por subagente sobre `6ce84b5e` e os logs de 22; conferido por amostragem; tabelas completas no relato, não guardadas)

**Esperas (corrige 22):** das 13,4 ms por quadro de "outras threads esperando a placa", ~10,6 são a
`GPUFencingThread`, uma thread auxiliar; só parte disso segura alguém. O que **segura a frente com a trás parada**:

| Espera | Por quadro | O que entrega | Grau |
| --- | --- | --- | --- |
| `Scheduler::Finish` na leitura de lista escrita pela GPU (`DmaPusher::ProcessGpuWrittenEntry` → `RasterizerVulkan::ReadGpuWrittenList` → `DownloadBufferMemory`) | 8,1 vezes, 2,8 ms | ~58 bytes de argumentos de draw por espera; cada `Finish` submete e espera **tudo** o que foi gravado até ali | medido |
| acquire nativo forçado (`ForceFencesForAcquire`, `native_acquire_fences=force`) | ~4,6 vezes, 4 a 5 ms | 13 MB/s de downloads de buffer que o jogo lê e as queries; nunca satisfaz o próprio acquire | medido no nível completo; hipótese no nível 1 |

A soma "trás ocupada + esperas = quadro" de 21 e 22 fecha em parte por coincidência: a trás fica parada 14 ms por
quadro, dos quais ~7 a 8,5 são essas duas esperas e o resto é a frente trabalhando sozinha. A referência (Fritchii)
copia a página da lista logo depois do dispatch que a escreve e espera só o tick dessa cópia, não um `Finish`.

**Escritas de registrador (nível completo, que infla o custo por entrada):** 2,28 milhões de entradas/s de 3D fora
do que disparam, 63 ns cada, 8,4 ms por quadro. As maiores: report por draw (`report_semaphore.query`, 45 mil/s a
628 ns: monta um `std::function`, pega `cache_mutex`); palavras de uniforme (`const_buffer.buffer`, 319 mil/s a
~73 ns, cada uma com tradução de endereço e entrada no acumulador de invalidação); `render_enable.mode` (43 mil/s a
338 ns, chama `FlushCaching`); `draw.begin` (253 mil/s, 99% repetindo o valor); endereço e tamanho do uniforme (398
mil/s a ~34 ns, armazenamento puro). Toda escrita de macro passa por chamada virtual, shadow, três tabelas de
flags e dois `switch`, mesmo quando o método não executa nada; as escritas fora de macro já têm um caminho curto
(`method_sink`).

**Itens que saem daqui:**

| Item | Ideia | Teto por quadro (hipótese) |
| --- | --- | --- |
| RR1 | escritas de registrador 1: escrita de macro que não executa nada pelo caminho curto que a de fora de macro já usa; palavra de uniforme com a tradução guardada e sem acumular invalidação de página quieta; report sem alocação | ~3 ms |
| LW | leitura de lista sem `Finish`: a trás copia as páginas de lista conhecidas logo depois do dispatch que as escreve, a frente espera só esse tick (porte próprio do Fritchii; mexe no consumidor `cut` de `gpu-produced-data-plan.md`) | ~2,5 ms |
| AW | acquire forçado: saber o que os 13 MB/s de downloads são e se dá para esperar só o tick deles | até ~4 ms; sem desenho |

**Tamanho do problema:** sem draws e sem dispatches o quadro ainda tem 19,5 ms (22). Os cortes listados aqui e em
20 somam uns 8 a 10 ms de 45. Para passar muito de 30 FPS nesta cena o preparo de draw (17 ms) precisa da reescrita
em paralelo; 60 FPS aqui não sai de uma lista de cortes.

## 24. A reescrita: o draw em paralelo (planejador, 2026-11-16; decisão do usuário: "pode partir pra reescrita"; desenho de contrato, revisão em lote)

**Por quê (22, 23):** o quadro do Ocarina é a trás ocupada (31 ms) mais as esperas que param a frente (7 a 8 ms).
Na trás, 17 ms são preparo de draw e 10 ms são escritas de registrador, as duas numa thread só, sem ponto quente.
Lista de cortes não chega: sem draw e sem dispatch o quadro ainda tem 19,5 ms. O que muda a conta é a trás deixar
de ser uma fila de uma thread.

**Forma final (os princípios de 3.4):** a frente já é a dona dos registradores (`FrontState`) e roda as macros. O
que sai dela passa a ser **dado**, não chamada: blocos de estado e, por draw, um pacote imutável. A trás vira dois
trabalhos que não se tocam, cada um com o seu cache e a sua trava: o lado das **texturas** (handles, views, alvos,
descritores de imagem) e o lado dos **buffers** (storage, vértice, índice, uniformes). Eles só se encontram na
gravação, que continua em ordem.

**Etapas, cada uma mensurável sozinha e desligável por política:**

| # | Etapa | O que muda | Teto na trás (hipótese) |
| --- | --- | --- | --- |
| PD-0 | medida: o draw de hoje já se divide? | cada lado marca a thread com o lado em que está; toda entrada do outro cache, do scheduler e da fila de descritores conta por sítio. Só estatística | 0; decide PD-1 |
| PD-1 | os dois lados em paralelo dentro do draw | uma thread auxiliar faz o lado das texturas enquanto a trás faz o dos buffers; faixas de descritores pré-calculadas por pipeline; gravações de cada lado em lista própria, juntadas em ordem fixa antes do registro do draw; draw com dependência cruzada roda em série e conta o motivo | ~5 a 6 ms |
| ST-1 | estado como dado | a frente manda as escritas de registrador que não executam nada em blocos; a trás aplica num laço (valor, shadow, flags), sem chamada por escrita. RR1 item 1 é o primeiro degrau | ~4 a 6 ms |
| LW | lista da GPU sem `Finish` (23) | cópia logo depois do dispatch, espera só do tick dela | ~2,5 ms de espera |
| PD-2 | pacote de draw e segunda thread de recursos | o draw para de ler `maxwell3d->regs` na resolução: lê o pacote. Só depois de PD-1 e ST-1 medidos | a decidir |

**Contrato de PD-1 (o que não pode ser violado):**
- Cada lado só entra no próprio cache e só pega a própria trava. Os registradores são só leitura durante o draw
  (a trás não aplica entradas enquanto prepara).
- Nenhum lado grava no scheduler nem na fila de descritores compartilhada: grava na lista e na faixa dele. A junta
  é um ponto só, na trás, em ordem fixa (texturas, depois buffers), antes de `ConfigureDraw`.
- A thread auxiliar é da trás: nasce e morre com ela, não tem fila própria, só o draw corrente; a trás espera por
  ela girando. Nada de trava nova: o repasse é um par de atômicos.
- O que cruza os lados não é paralelizado: buffer de textura, barreira depois de cópia, laço de realimentação,
  mudança de reescala, qualquer coisa que PD-0 contar. Esses draws seguem pelo caminho de hoje, contados por motivo.
- Política `draw_sides = serial | parallel` (padrão `serial` até PD-0 dar zero cruzamento nos quatro jogos).

**O que derrubaria:** PD-0 mostrar cruzamento na maioria dos draws; o repasse custar mais do que o lado menor
(~2 µs por draw); a máquina sem núcleo livre (hoje 6,1 de 8 ocupados, um deles o jogo girando em espera).

**Expectativa, dita antes de medir:** trás de 31 para ~19 a 21 ms com PD-1 e ST-1; com LW, quadro perto de 28 a
30 ms no nível 1 (hipótese). É ~35 FPS, não 60. PD-2 é o que vem depois, se os números pedirem.

### 24.1 O que os recomps do mesmo jogo fazem (levantamento de leitura, 2026-11-16; Longshot `01d3ee79`, NX2navi `52569592`; relato de subagente, não conferido por mim)

Os dois recompilam o código do jogo e implementam a API NVN2 direto em Vulkan; não têm fluxo de comandos de GPU para
interpretar, então o custo de registrador que temos (23) não existe neles. O que serve aqui, como regra geral:

| Ideia deles | O que trocaria aqui | Onde entra |
| --- | --- | --- |
| argumento de draw escrito pela GPU fica na GPU: conversão na placa e `IndirectCount` | a leitura de volta das listas (8 esperas por quadro, item LW) | substitui o desenho de LW quando a lista só carrega contagens; pede leitura de `gpu-produced-data-plan.md` |
| passada só de estado, foto a cada N draws, e segmentos de ~160 draws gravados em paralelo | a fila de uma thread da trás | é a forma de PD-2; confirma a ordem PD-1 → PD-2 |
| esperar só o valor da escrita de volta que a CPU vai ler; terminar a espera do jogo antes do trabalho de fim de quadro | o acquire forçado (item AW) | AW ganha desenho a partir disso |
| escrita da GPU fica no espelho; a CPU traz no primeiro toque, por falha de página | os 13 MB/s de downloads | UM-3 muda de forma (`unified-memory-plan.md`) |
| laço de espera detectado e cedendo o núcleo | o núcleo 0 girando 8 milhões de vezes por segundo | sem item: aqui seria no tradutor de CPU |

**O que derruba uma hipótese nossa:** leitura direta da memória importada foi lenta nos dois (voltaram a espelhos):
UM-2 como "ligar direto" perde prioridade; H2 de `unified-memory-plan.md` fica como provavelmente falsa.

### 24.3 PD-1a: o draw reordenado em dois lados, ainda numa thread (planejador, 2026-11-16; desenho fechado; classe contrato)

O relato de PD-0 (24.2) achou, só lendo o código, os cruzamentos que impedem o paralelo hoje. PD-1a tira cada um
**sem criar thread**: o draw passa a ser pré-passo, lado das texturas inteiro, lado dos buffers inteiro e junta. A
imagem tem de ficar igual, e a linha `Draw sides` tem de passar a dar ~100% divisível. Só então PD-1b liga a thread.

| Cruzamento (24.2) | O que PD-1a faz |
| --- | --- |
| fila de descritores com um cursor, lados alternando por estágio | o pipeline calcula uma vez as faixas de cada lado por estágio; `Acquire` no pré-passo; cada lado escreve só nas suas faixas |
| download de tabela em buffer feito do lado das texturas (`prepare_buffer_table`, `single_record`) | vai para o pré-passo, antes dos dois lados |
| `maxwell3d->dirty.flags` escrito pelos dois lados (mesma palavra) | cada lado acumula as flags que quer ligar ou limpar numa máscara própria; a junta aplica |
| buffer de textura (view de um lado, binding do outro) | o draw com buffer de textura segue pelo caminho de hoje, contado |
| `PostCopyBarrier` e `any_buffer_uploaded` | vão para a junta |
| pool de staging e scheduler compartilhados | em PD-1a ficam como estão (uma thread); PD-1b dá lista e faixa de staging por lado |

Política `draw_sides = legacy | split` (padrão `legacy` até a imagem ser conferida no Windows; `split` é a ordem
nova numa thread). **Derrubaria:** imagem diferente com `split`; `Draw sides` abaixo de ~95% divisível com `split`.

## 25. Rodada de `12bc77a3`: o draw em dois lados e o lote de registradores (planejador, 2026-11-16; `logs/2026-11-16-lados-12bc77a/`; uma partida de cada)

- **PD-0 e PD-1a (24, 24.3):** com `draw_sides=legacy` o draw é 0% divisível (escrita de flag compartilhada 34 mil/s,
  cache de buffers entrado do lado das texturas 13 mil/s); com `split`, **100% divisível**, 813.992 faixas de
  descritor conferidas sem nenhuma curta, longa ou não escrita, 0 conflito de flag, nenhum pipeline caindo no corpo
  antigo. Por draw, nível completo: texturas 2,55 µs, buffers 3,67 µs, resto 1,40 µs. Quadro igual nos dois (59,3 e
  58,6 ms). As duas capturas sem estatísticas mostram a mesma imagem, 24 e 23 FPS; **falta o usuário confirmar**.
- **RR1 (`ring_shortcuts`, 23):** 0 divergências em 1,55 milhão de classificações; o caminho curto pega 862 mil de
  2,0 milhões de escritas de macro por segundo e 100% das palavras de uniforme ficam fora do acumulador (os lotes de
  `FlushCaching` foram a zero). **Ganho em quadro: nenhum** (45,9 ms com e sem, nível 1; trás 31,8 contra 32,2 ms).
  **Retirada:** a hipótese de 23 de que o custo das escritas de registrador está no caminho por entrada.
- **FE com `gpu_written_lists=cut`:** 28 FPS na captura (era 7 FPS em `gpu-produced-data-plan.md` 15.21); o log
  `172739` tem erros `Unmapped Device ReadBlock` a comparar com uma partida sem `cut`.
- **Compute:** os dispatches são 0% divisíveis pelo mesmo motivo do draw antigo (o `Acquire` da fila no meio) e o
  lado dos buffers domina (10,9 µs de 12,2 por dispatch): paralelizar o compute não rende.

**Teto de PD-1b:** o lado menor, ~2,5 µs por draw × ~2.900 draws ≈ 7 ms por quadro no nível completo; menos sem
estatísticas e menos o repasse. O que vem a seguir, em ordem e com portões, está em `performance-roadmap.md`.

### 25.1 Respostas do usuário ao pedido de `performance-roadmap.md` 6 e o alvo (planejador, 2026-11-16)

- **Imagem de `oot-split` igual à de `oot-play`: sim** (usuário). Com 25 (100% divisível, 0 erro de faixa, 0 conflito
  de flag), `draw_sides=split` passa a padrão em `c8dfb952` (decisão vigente de `plan.md` 4: conferência com zero
  diferença liga por padrão no `dev`). Devidos antes do `main`: a imagem com `split` no FE, Bananza e Pokopia (cada
  partida comum do próximo build já a mostra) e o A/B contra `legacy`. **Derrubaria:** imagem diferente num desses
  jogos que volte com `EDEN_POLICY=draw_sides=legacy`.
- **FE com `cut`: imagem certa** (usuário). Vai ao dono do item (`gpu-produced-data-plan.md` 15.48: o padrão ainda pede
  a folhagem do Ocarina e o custo nos quatro jogos). Falta a partida `fe-play` com log para ver se os `Unmapped Device
  ReadBlock` de `172739` também aparecem sem `cut`.
- **Fritchii `v5.8.4` na sacada (captura do usuário, mesmo dia das nossas de 25):** 37 FPS, 27,54 ms, escala 1x,
  modo TV, com "Preparing shaders 8%" na barra (compilação em segundo plano, que pode baixar o número dele). É
  triagem (armadilha 1 do roteiro), não medida por CSV. As nossas, sem estatísticas: 23 e 24 FPS (~42 ms).
  **Alvo provisório: 1,2 × 37 ≈ 44 FPS, ~22,5 ms por quadro** (era ~49 sobre os 41 de um perfil antigo).
- **Leitura (hipótese, a conferir com o perfil de CPU):** a distância é ~15 ms por quadro. O Fritchii tem a mesma
  divisão em frente e trás (`findings.md`, linhas de EXP3 e EXP10), e a nossa trás fica ociosa ~14 ms por quadro
  (roteiro 2: frente parada esperando a placa 7 a 8,5 ms, frente sozinha 5 a 7 ms). A maior parte da distância
  deve estar no que serializa as duas threads, não no preparo do draw. O alvo (~22,5 ms) fica perto do piso sem
  draw nem compute (19,5 ms, registro 22): PD-1b sozinho não chega lá. Por isso o roteiro passa a pedir também
  um perfil do Fritchii no mesmo ponto, e a leitura das listas sem `Finish` (passo 4, LW) sobe de peso: é o que a
  referência faz (`Nx2ReadListCopy`, `gpu-produced-data-plan.md` 15.48 item 2) e nós não. **Derrubaria:** o perfil
  do Fritchii mostrar a trás dele ocupada perto dos 27 ms, ou o nosso mostrar a trás como o caminho crítico.
- Parte do quadro do Fritchii pode vir de remendo por título (EXP24 e EXP25, que não portamos: `findings.md`); a
  comparação mede o que temos de cobrir com regra geral, não o que ele faz de forma limpa.

### 25.2 Um planejador só, e o que isso muda na ordem (planejador, 2026-11-16)

**Decisão do usuário (2026-11-16):** "não tem outro planejador no momento; avoque as competências de qualquer outro
planejador" (`plan.md` 4). As command lists escritas pela GPU (`gpu-produced-data-plan.md` 15) e os shaders passam a
este roteiro.

**Convergência (verificado nos docs, não no código):** a leitura de lista escrita pela GPU é ao mesmo tempo (a) o que
segura o `cut` fora do padrão (Bananza ~28% de custo, 15.48), (b) 2,8 ms das esperas da placa no Ocarina (23, passo 4
do roteiro) e (c) o que o Fritchii faz de outro jogo (cópia na hora do produtor, 15.48 item 2). Os contadores que
decidem entre a metade barata (15.52 B1: página sem escrita nova da GPU não drena) e a cópia (B2) já estão no `dev`
(15.53) e nunca rodaram no Windows.

**O que falta para o `cut` virar padrão (15.48):** FE, imagem certa (15.56); Ocarina, a folhagem aparece desde S17.6,
falta o usuário dizer se está igual à do Fritchii; Bananza, a medida de 15.53 e o custo; Pokopia, nenhuma partida com
`cut`. Os três dados entram na próxima rodada (`performance-roadmap.md` 6).

**Ordem:** PD-1b continua o próximo código (o levantamento do estado compartilhado está em curso). Se a linha de 15.53
no Bananza mostrar que B1 pega a maior parte, B1 passa à frente de PD-1b: destrava a imagem do Bananza e o Ocarina sem
`EDEN_POLICY` (`AGENTS.md` 1, imagem antes de velocidade) e tira espera do Ocarina. **Derrubaria:** a linha mostrar
download com escrita nova em quase toda entrada positiva (então é B2, com desenho próprio, e PD-1b segue primeiro).

## 26. PD-1b: o lado das texturas numa thread auxiliar (planejador, 2026-11-16; desenho fechado; classe contrato; revisão em lote)

**Base:** levantamento por subagente do estado que o lado das texturas toca em `ConfigureSplitImpl` (sobre `4f481714`;
relato não guardado). Conferi no código os quatro pontos que mudam o desenho: (1) rascunhos `static thread_local` do
corpo `split` (`views`, `samplers`, `compact_*`, `sampler_memo`, `pre_steps`, `buffer_texture_bytes`) escritos no
pré-passo e lidos no lado das texturas: noutra thread seriam outra instância, e o `sampler_memo` sem `Reset` daria
sampler velho sem erro; (2) a trás pega `buffer_cache.mutex` e `texture_cache.mutex` juntos durante o draw inteiro
(`RasterizerVulkan`, antes de `Configure`); (3) o upload acelerado do cache de texturas lê a memória do jogo pelo
caminho seguro, que chama `FlushRegion` e pega `buffer_cache.mutex`: na auxiliar seria um impasse com a trás girando na
junta; (4) `Scheduler::EndRenderPass` mexe no cache de queries e no estado do scheduler. Além disso (relato, não
conferido linha a linha): o pool de staging, o `BlitImageHelper` e as passadas de compute (ASTC) são compartilhados e
só a trás pode usá-los. Medido em 25: o lado das texturas chama o scheduler 0,15 vez por draw parado (0,24 a 0,40 em
carga); ~94% dos draws não chamam nada que seja só da trás.

**Mecanismo:**
1. **Contexto por draw:** os rascunhos `thread_local` do corpo `split` viram um objeto da trás passado por referência ao
   lado das texturas (o legado e o compute ficam como estão).
2. **Auxiliar:** uma thread por thread de trás, criada no primeiro draw `parallel` e encerrada com o rasterizador. Uma
   vaga de trabalho só: a trás publica o draw (contador de sequência atômico), faz o lado dos buffers e gira na junta
   até a auxiliar marcar o fim. Entre draws a auxiliar gira por um tempo curto e depois dorme (`atomic::wait`);
   dormir por draw custaria mais que o ganho (acordar leva microssegundos). Ela ocupa um núcleo enquanto há draws.
3. **Portão "só da trás":** um `thread_local` diz que a thread é a auxiliar. Toda entrada que só a trás pode usar
   verifica e, na auxiliar, **pede à trás e espera**: `Scheduler` (todo `Record`, `RequestOutsideRenderPassOperationContext`,
   `RequestRenderpass`, `Flush`, `Finish`, `EndRenderPass`), `StagingBufferPool`, `BlitImageHelper`, as passadas de
   compute e o pool de descritores delas, e `RasterizerVulkan::FlushRegion` (e as outras entradas que a memória chama no
   caminho seguro). A trás, depois do lado dos buffers, atende os pedidos em ordem até a auxiliar terminar. O pedido roda
   na trás, sob as travas dela, com o **overlay de flags do lado das texturas** como o atual. Efeito: num draw que pede,
   o resto do lado das texturas espera o lado dos buffers acabar (fica em série, correto); nos outros, os lados correm
   juntos. O portão é um teste de `bool` por chamada no caminho comum.
4. **Cursor de descritores por lado:** o lado das texturas escreve a sua faixa por um escritor próprio (mesma forma das
   chamadas `Add*` que `PushImageDescriptors` usa), sem tocar o cursor da fila.
5. **Flags e exceção:** a auxiliar instala o overlay do lado das texturas como o seu atual; exceção na auxiliar é
   guardada e relançada na junta, depois do lado dos buffers (nunca aplica flags fora da junta).
6. **Estatísticas:** na auxiliar, `BackStats::Mark` e as sondas de lado não escrevem (o tempo do lado das texturas
   entra no do lado dos buffers, e a espera na junta ganha um marco próprio). Com as sondas de lado (`Draw sides`) ou a
   conferência de faixas ligadas, `parallel` roda em série como `split`, contado.
7. **Travas:** a trás continua pegando as duas travas para o draw inteiro; a auxiliar roda sob essa posse, sem pegar
   trava. Substitui a frase do contrato de 24 "cada lado só pega a própria trava".
8. **Ordem das gravações:** num draw que pede, o que o lado das texturas grava fica depois do que o lado dos buffers
   gravou (em `split` era antes). **Hipótese:** não é observável, porque os lados tocam recursos disjuntos e o estado
   ligado sobrevive ao fim de passada. Conferência: a imagem.

**Política:** `draw_sides = legacy | split | parallel`, padrão `split`. **Linha `Draw sides parallel`** (nível 1):
draws em paralelo, draws com pedido à trás e pedidos por tipo, draws em série por motivo, espera da trás na junta e
giro da auxiliar, em µs por draw.

**Testes:** a vaga e o portão num cabeçalho puro (`video_core/draw_side_worker.h`), com casos de duas threads (ordem
dos pedidos, valor de volta, exceção relançada na junta, encerramento com a auxiliar dormindo e girando) no
`frame-stats-harness` ou num novo, com mutações (pedido atendido fora de ordem, junta sem esperar, exceção perdida).
Política no `policy-harness`. `msvc-check` nos `vk_*`. O resto só compila no Windows.

**Portão (`performance-roadmap.md` 5, passo 1):** esperado −4 a −6 ms por quadro no nível 1 (hipótese). Menos de 2 ms,
travamento ou imagem diferente: fica opcional e o roteiro segue. **Derrubaria o desenho:** pedidos à trás em muito mais
que ~6% dos draws na sacada (então o lado das texturas não é independente na prática), ou a espera na junta perto do
tempo do lado dos buffers.

### 26.3 O perfil de CPU do Fritchii na sacada (planejador, 2026-11-16; `logs/2026-11-16-fritchii-perfil/`; um perfil)

- **Trás do Fritchii:** ocupada 87% de um núcleo (872 ms/s); a ~35 FPS (o usuário, de memória), ~24,9 ms por quadro, e
  ociosa ~3,7. Por função (inclusivo, ms por quadro): `RasterizerVulkan::Draw` ~13,3 (`ConfigureImpl` ~7,6);
  `Maxwell3D::CallMethod` ~16,5 (com os draws); o resto do laço da trás ~7,9.
- **Frente do Fritchii:** 94,5% de um núcleo; `Drain` 22% (~6 ms por quadro esperando a trás), macro JIT 14%.
- **Nós na sacada (`194041`, nível 1):** trás ocupada 31,8 ms e **ociosa 13,9 ms** por quadro; frente esperando a trás
  22 ms por quadro.
- **Leitura (medido de um lado, hipótese no outro):** a maior diferença é a trás parada (~10 ms por quadro a mais que a
  dele), não o custo do draw (ele ~13,3 ms por quadro de draw, nós ~15 a 17). Confirma 25.1: o caminho é o passo 4
  (o que faz a frente parar a trás: listas, acquire forçado, drenos). Para comparar função por função falta um perfil
  nosso **na sacada, no build atual**: o de 12/11 é na saída da cabana e de um build antigo.
- **Interferência declarada:** o Fritchii ainda pré-compilava shaders (4 threads `VkPrecompile`, ~1,4 núcleo); a
  máquina tinha 8,2 de 16 núcleos lógicos ocupados.

## 27. C-3: o acquire sem dreno (planejador, 2026-11-17; levantamento por subagente sobre o `xFritchx` `85c513f`, conferido por amostragem; relato inteiro fora do repositório)

**Medido (Zelda na sacada, `173845`, nível completo):** drenos da frente por origem: acquire novo 1.506/s (205 ms/s; o
dreno incondicional do ramo nativo de `Puller::ProcessSemaphoreTriggerMethod`), sondagem de acquire em espera 572/s
(`CanResumeNativeAcquire`), memória de macro 1.395/s. Dos acquires, 775/s já estavam satisfeitos antes do dreno; 1.185/s
são `gequal`.

**O que a referência faz (lido, não rodado):** cinco regras em cadeia; a primeira responde pela palavra quando a página
não foi escrita pela GPU e nenhuma escrita conhecida está na fila; uma guarda (`EXP34`) recusa quando há escritor na
fila da palavra (reset de contador: a imagem lavada do Castle Town). A liberação por conclusão de QMD de compute é ponto
cego declarado lá. O corte das listas dela só faz esperar quando há escritor de compute ou cópia pendente.

**O que muda o tamanho do item aqui (verificado):** o dreno do acquire é também o corte das listas (`dma_pusher.cpp`,
"Acquires (semaphore, native) drain already"). Sem dreno, a entrada seguinte espera a trás chegar ao corte
(`WaitListCut`). O ganho depende de estreitar essa espera, o que é mudança de 15.13, além do porte.

**Passo A, desenho fechado (classe contrato; não muda comportamento):** política `native_acquire_answer = drain | verify`,
padrão `drain`. Com `verify`, antes do dreno do acquire novo, uma decisão pura (`engines/native_acquire_readable.h`)
responde "satisfeito sem dreno" só quando: operação `gequal`; a palavra lida já satisfaz; a página não tem o bit de
escrita da GPU; nenhuma escrita anotada à palavra, dispatch de compute nem escrita sem faixa acima do `consumed` da trás
(o rastreador de `macro_memory_reads`, com uma consulta nova e `ConsumedNow()`); fora do apelido de syncpoint; sem
fences atrasados. Depois drena como hoje e conta: acquires que seriam respondidos; os que o dreno desmente (**defeito,
tem de ser ~0**); recusas por motivo; e, dos respondidos, quantos têm escritor pendente antes do corte (o que a espera
estreitada ainda pagaria). Sem o rastreador (política `drain` de macro, sem macros na frente) ou sem listas: sempre
`drain`, contado.

**Portão para o passo B (responder de fato e estreitar o corte):** respondidos ≥ ~500/s no Zelda com desmentidos em 0, e
a maior parte sem escritor pendente. Senão o item morre aqui, com o número.

### 27.1 Rodada de `c2502df6`: a escolha das listas acertou; C-3 não passa o portão (planejador, 2026-11-17; `logs/2026-11-17-auto-c3a-c2502df/`; 60 s parado, uma partida de cada)

- **Build:** primeira compilação MSVC do overlay, de LW-1c e de C-3 A: compilou. Overlay: as linhas aparecem (captura do
  usuário); a altura fixa cortava o texto, corrigido (cresce até o que o layout pede).
- **`auto` das listas (15.65), padrão:** Zelda `065841` 46,1 ms (21,7 FPS; melhor modo fixo 46,5); DK `070024` 36,7 ms
  (27,2 FPS; melhor modo fixo 36,5); FE `065626` 37,0 ms, sem entrada positiva. Dentro do critério de 1 ms. Zelda: 239
  cortes/s só alugados e 87/s comprados na primeira entrada; DK: 59/s comprados na primeira. Os custos medidos ainda
  parecem altos (`E` 208 a 1.009 µs no Zelda, 936 no DK): a decisão acertou, a escala de `E` fica a conferir.
- **C-3 passo A (`070301`, `verify`):** 2.460 acquires novos/s; **respondidos sem dreno 24/s**; desmentidos 0. Recusas:
  palavra ainda não satisfeita 1.016/s, dispatch de compute na fila 812/s, operação não `gequal` 562/s. O portão pedia
  ≥ ~500/s. **Decisão: C-3 `encerrado` aqui** (a regra exata quase nunca se aplica: o jogo de fato espera trabalho da
  trás em 4 de cada 10 acquires, e em outro terço há compute pendente). A partida 173845 que dava 775/s "prontos antes
  do dreno" contava os prontos sem olhar o que estava na fila. O modo `verify` fica como diagnóstico.

### 28. Parecer dos diffs de desempenho sobre `3c226016` (revisor, 2026-11-17)

**Veredito:** MD e C-3 bloqueados. E2a, PD-0/1a/1b, CL1, GC, ID, RR1 e diagnóstico `diag_skip` aprovados na leitura; os gates de produto continuam. [B] abertos: MD-B1, C3-B1.

- **[B] MD-B1:** a leitura sem dreno ignora draws desde a foto. O item 14.3(5) assume a semântica do hardware. Há
  escrita de SSBO gráfica em `BufferCache::BindHostGraphicsStorageBuffers` (`SynchronizeAndMarkStorageBinding`), mas
  `Tracker::ClassifyAs` só barra dispatch, notas sem faixa e escritas anotadas. Uma macro na mesma página pode ler
  RAM sem o flush que vê a escrita. Fecha com prova do contrato de visibilidade e caso dirigido, ou fallback
  conservador para escrita gráfica que possa atingir a leitura. Zero diferenças na partida do Ocarina não prova esse caso.
- **[B] C3-B1:** `DecideAcquireAnswer` lê com `TryRead<u32>` antes de saber se há escritor enfileirado ou se o
  endereço é alinhado. `TryRead` faz memcpy comum e o escritor da trás pode estar copiando para o mesmo endereço;
  o acquire de `ConsumedNow` só ordena trabalho já consumido. Rejeitar entradas inseguras antes da leitura e
  demonstrar que qualquer escritor simultâneo remanescente é excluído ou usa o mesmo acesso sincronizado.
- **[D] E2a-D1:** o espelho não reserva o estado que observou entre a leitura do bit e Collect. A rodada do FE já contou
  nove divergências num modo de conferência; ainda faltam os demais jogos e um caso com mudança de dono nesse intervalo.
- **[D] PD-D1:** as sondas de lados/faixas serializam `parallel` (`ConfigureSplitImpl`). A rodada nível 1 exercita a
  thread, mas não compara o conteúdo dos descritores. Antes de promover, comparar payloads no caminho realmente
  paralelo e cobrir pipeline que cai no corpo legado, retomada após submit e render target que muda de escala.
- **[D] CL1/GC/ID/RR1:** as comparações registradas são locais. As sondas completas de ID/CL1 executam o caminho
  antigo, e o ganho somado de FE não isola o relógio. Manter o A/B por política antes do `main`.
- **Fora do diff:** nada.

**Rodou:** leitura e os resultados registrados em 14, 19, 25–27. **Não rodou:** Windows/Vulkan nesta sessão.

### 28.1 Delta de MD-B1 e C3-B1 (planejador, 2026-11-18; `d7fd0675`, `bb6fb1c3`)

- **C3-B1 (`d7fd0675`):** `DecideAcquireAnswer` reúne primeiro o que exclui escritor da trás (página escrita pela GPU,
  escrita na fila, endereço desalinhado ou sem tradução, dispatch, sem faixa, shim, fences atrasados) e só lê a palavra
  quando `NativeAcquireReadable::MayReadWord` deixa. Os motivos da palavra passam ao fim da ordem. Escritor que sobra:
  a CPU do próprio jogo. Teste e mutante `word-read-always-allowed`; grupo do acquire 24/24.
- **MD-B1 (`bb6fb1c3`): fallback conservador.** Depois das regras da foto, `GuardGpuWrittenPages` recusa acerto e
  encaminhamento quando alguma página lida tem o bit de `GpuWrittenPages`; com as listas desligadas os bits não são
  alimentados e toda leitura drena (motivos `GpuWrittenPage` e `GpuWrittenUnfed`, na linha). Marcam o bit: storage
  gráfico e de compute (só a janela provada, como o download), buffers de textura escritos, transform feedback, cópia
  DMA. Custo num acerto: uma carga atômica por página lida.
- **Resíduos declarados, não fechados:** (1) a **primeira** escrita da GPU numa página, por draw ainda na fila quando a
  frente decide (o bit só sobe quando a trás executa); contador sempre ligado `written_during_drain` nas leituras
  drenadas. (2) **Imagens** do cache de texturas não entram no bitmap: só a regra da espera as cobre. (3) Valor de
  report selado tarde: só a regra da espera, como antes. A prova do contrato de visibilidade não foi feita.
- **Rodou:** frame-stats 289 casos ×3; back-stats 31; 13 mutações `mdb1-*` e as suítes inteiras (120, 42, 24, 16, 48)
  mortas; msvc-check 0 achados. **Não rodou:** jogo; quanto a guarda custa em drenos no Ocarina.

### 28.2 Parecer dos deltas de MD-B1 e C3-B1 sobre `32264541` (revisor, 2026-11-17)

**Veredito:** bloqueado. [B] abertos: MD-B1 e C3-B1.

- **[B] MD-B1:** a guarda cobre páginas de buffer já marcadas e drena quando os bits não são alimentados.
  A primeira escrita ainda permite um acerto: tire uma foto, enfileire um draw com SSBO gravável, e leia o
  mesmo endereço antes de a trás chegar a `MarkWrittenBuffer`. `Tracker::ClassifyAs` não barra o draw,
  `GuardGpuWrittenPages` vê o bit limpo e `AnswerRead` lê RAM sem flush. `written_during_drain` só mede os
  casos que já drenavam. Imagens continuam fora do bitmap mesmo depois da gravação. Esses dois resíduos
  mantêm o bloqueio: a espera do guest só bastaria se o contrato de visibilidade fosse demonstrado.
  Fecha com essa prova ou fallback antes de ler nesses casos, mais casos dirigidos para primeira escrita e imagem.
- **[D] MD-D1:** o resíduo de report selado tarde foi declarado. A cobertura desse produtor deve acompanhar
  a prova de visibilidade, sem usar o contador de primeira escrita como evidência de correção.
- **[B] C3-B1:** `MayReadWord` agora roda antes de `TryRead` e barra os escritores rastreados da trás. Ela não
  exclui a CPU do guest. `TryRead<u32>` e `Memory::Impl::Write<T>` ainda fazem memcpy comum na memória
  compartilhada, sem ordem entre o probe e um store concorrente. Modelar a corrida do guest não autoriza
  a corrida C++ no host. Fecha com um protocolo válido nos dois lados ou retirada do probe de leitura.
- **Fora do diff:** a sonda antiga de estatísticas `word_before` em `ProcessSemaphoreTriggerMethod` também
  lê antes de `DrainBack`, sem a nova guarda. Risco preexistente, independente do delta, para a fila do planejador.

**Rodou:** leitura dos dois diffs, integração e relatos. **Não rodou:** suítes já registradas, Windows e jogo.

### 28.3 Segundo delta de C3-B1; MD-B1 fica aberto (planejador, 2026-11-18; `6e4e274c`)

- **C3-B1: a leitura saiu.** Nenhuma leitura de memória do jogo pela frente antes de `DrainBack` no acquire nativo:
  saem o modo `verify` e a política `native_acquire_answer` inteira (valor antigo em `EDEN_POLICY` passa a ser erro),
  `native_acquire_readable.h`, a linha "Native acquire answer" e a sonda `word_before` que o parecer apontou fora do
  diff. Em "Split drains by caller" ficam os acquires prontos **depois** do dreno, pela última liberação.
- **MD-B1 não tem delta:** decisão do usuário em `plan.md` 4 (foto padrão só no `dev`; `drain` na promoção ao `main`).
- **Rodou:** policy 90 ×6, frame-stats 283 ×3, back-stats 31 ×6; msvc-check 0 achados. **Não rodou:** a suíte inteira
  de mutantes de política; `command-list-harness` (não compila desde antes), então `puller.cpp` só passou no msvc-check.
