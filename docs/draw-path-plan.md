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
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional, ~1 ms no Ocarina, abaixo do portão (26.2); diffs `aprovado`; **PD-2 E1–E3 `aprovado`; E4 `bloqueado` por B2, B3 e B5 (29.13); padrão `off`** | 24, 26, 29, 29.12–29.13 |
| C-3 | acquire respondido sem dreno e corte das listas estreitado | caminho exato `encerrado` (24 de 2.460 acquires/s); relaxado `bloqueado` por C3-B1/B2, padrão `drain` | 27.1, 28.4, 30–30.1 |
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

### 29.6 E4 entregue e deltas de PD2-E3-B1 e PD2-E1-D1 (planejador, 2026-11-18; `001ae46e`..`eecaf223`; `render_thread` padrão `off`; não compilou no MSVC nem rodou em jogo)

- **`render_thread=on` (relaxado, declarado em 29.4):** draws simples (indexado ou de array, pipeline pronto, corpo
  `split`, handles como elementos simples) são postados; a trás corre à frente. Implica `draw_sides=split` e
  `buffer_commands=staged`. Recusado com `draw_sides=parallel` e no driver proprietário da AMD (roda `off`, com log).
- **Trás:** `FlushCaching`, pipeline, motivos de empréstimo, captura das palavras de handle, lado dos buffers com os
  comandos destacados no pacote, atualização da visão. **Render:** lado das texturas, replay dos comandos, descritores,
  estado dinâmico, queries, gravação. A render lê uma segunda `Maxwell3D` por canal, alimentada pelos deltas da E3.
- **Emprestado, contado por motivo:** `DrawTexture`, indireto, índice inline, pipeline não pronto, mesh, texel
  buffer, tabelas de handle (arrays de uniforme de 16+ elementos, tabelas em buffer, registros: **os arrays grandes
  do FE ficam aqui**), condição, transform feedback, diagnóstico. Clears, queries, fences, dispatch e fim de quadro
  continuam alcançando a render antes (E5).
- **Deixas declaradas, com contador na linha `Render thread`:** leitura adiantada (imagem registrada sobre página
  escrita depois do pacote; log nas 8 primeiras); guarda de escrita do fluxo ("caught R up", "ahead of R");
  `PacketTicks` **não ligado**: a render segura o envio periódico enquanto a trás prepara ou está à frente ("R
  submissions held"; se for alto e o quadro piorar, é o primeiro suspeito). Dreno da frente espera tudo o que foi
  postado (conservador). `verify` só confere o caminho emprestado; draw postado não é comparado.
- **PD2-E3-B1 (`85b865db`):** enquanto um programa HLE roda, todo pacote anota de novo os campos dele; a chamada de
  firmware, o ponteiro de carga de macro e o ajuste AMD de `logic_op` anotam a palavra. Caso dirigido de dois draws
  HLE com bases diferentes; o mutante que tira a anotação falha no segundo. `verify` teria mostrado "words > 0".
- **PD2-E1-D1 (`e461f071`):** replay que lança descarta o pacote (contado) e a exceção segue; teste e mutante.
- **Rodou:** frame-stats 345 ×3 (TSan: marcas de página concorrentes, terceira thread drenando com 20 mil pacotes),
  back-stats 34 ×6, policy 93 ×6; mutantes 33+6+7+3+6 mortos; msvc-check 0 achados, também com `--all-lines` nas seis
  unidades. **Não rodou:** build real, jogo, 3 mutantes novos de política. **Riscos da primeira partida
  (hipótese):** ordem de travas numa escrita da trás com `texture_cache.mutex` tomado; invalidação da trás lendo a
  visão enquanto a render a atualiza; busca de pipeline em dobro no draw que acaba emprestado.


### 29.10 Segundos deltas de PD2-E4-B1, B2, B3 e B5: regra estrutural por item (planejador, 2026-11-18; `e281c588`..`52ccd8dc`; não compilou no MSVC nem rodou em jogo)

- **B2 (`e281c588`):** a trás não espera a render dentro da própria metade (onde segura `buffer_cache.mutex`):
  espaço da fila de descritores conferido antes (`Fits`; sem espaço, alcança a render sem trava, contado), pacote
  de comandos cheio cresce em vez de reproduzir, conversão de índice emprestada. **Alarme, tem de dar 0:** "E waited
  for R holding a cache lock". `ExclusiveServer::ServeUntilEmpty` olha de novo depois de soltar o servidor.
- **B1 (`6f095088`):** tabela de dono de cada objeto que os dois runtimes recebem (no relato; scheduler, filas de
  descritores, passes de compute, caches, alocador). Motivo novo de empréstimo: conversão de índice (quads, índice
  de 8 bits sem suporte), o único uso de passe de compute pela trás. Com `on`, o VMA é criado com as próprias travas.
- **B3 (`90820bd3`):** `CappedTicks`: com `on`, um tick só conta como concluído abaixo de um teto publicado quando a
  render tocou tudo o que foi postado e a trás não preparava; vale para qualquer envio (periódico, ASTC, `Finish`
  de queries). Custo possível: outras threads veem a conclusão mais tarde, até o teto seguinte.
- **B5 (`52ccd8dc`):** `PoolSet` remarca as páginas dos pools sempre que a geração de mapeamento do gerenciador de
  memória anda (todo `Map`, `MapSparse`, `Unmap`); outras threads só movem a geração. **Deixas contadas:** página
  de pool não mapeada na marca; além de 8 pools distintos o mais antigo deixa de seguir remapeamento ("pools dropped").
- **Rodou:** frame-stats 355 ×3 (TSan), back-stats 34 ×6; 13 mutantes mortos; msvc-check 0 achados, também com
  `--all-lines` em 7 unidades. **Não rodou:** build real, jogo; as regras de posição no código (nada de espera na
  metade, tabela de donos, espera limitada da trás) não têm teste direto: o alarme cobre a primeira numa partida.

### 30. C-3 relaxado: `acquire_answer`, o acquire respondido sem o dreno como no Lichii (planejador, 2026-11-18; `c161a331`..`afbfabb6`; porte próprio do xLichx `9c9a1dfa`; padrão `drain`; não rodou em jogo)

- **Modos:** `drain` (exato, padrão), `noted` (relaxado), `verify` (decide como `noted`, drena e compara: late,
  unlanded, wrong, decreased). A virada do padrão para `noted` está pronta no branch local `c3-flip` (`dfdc5a73`) e
  entra depois da partida de `verify`.
- **Regra (`engines/acquire_answer.h`, `Decide`):** só GEQUAL, com split ativo, macros na frente, releases que caem
  na hora, `gpu_written_lists=cut`, palavra traduzida e fora de página escrita pela GPU. A última liberação do
  puller anotada para a palavra (`ReleaseNotes`, 4.096 células, só a frente) decide enquanto está na fila: valor
  conhecido que basta responde e faz a próxima entrada de lista esperar por ela; valor curto, não atendido sem
  ler; desconhecido ou expulso, drena. Sem nada na fila, lê a palavra (carga atômica). Sondagem não atendida em
  turno ocupado espera sem drenar, com um dreno por 1 ms; em turno ocioso drena como hoje.
- **Diferenças da referência:** só liberações do puller são anotadas (lá também reports 3D, compute, DMA e QMD);
  sem o latch de espera nem o espelho de páginas; qualquer fence atrasada drena.
- **Deixas contadas:** palavra que só avança (verify `decreased`); escritas que a frente não anota, limitadas pela
  válvula (verify `late`/`wrong`); leitura atômica com trabalho na fila ("memory reads with work queued", mede a
  exposição); imagem sobre a palavra. **Não feito:** a previsão de liberação por QMD (pede uma cópia do escalonador
  de QMD na frente, ~650 linhas na referência); a parcela aparece em "from memory with compute queued".
- **Rodou:** frame-stats 364 ×3 (TSan), policy 94 ×6, back-stats 35 ×6; mutantes 35+5+3 mortos; msvc-check 0
  achados com `--all-lines`. **Não rodou:** `command-list-harness` (já quebrado no `dev`; `puller.cpp` só passou
  pelo msvc-check), build real, jogo.

### 30.1 Parecer do C-3 relaxado sobre `1b08f48a` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] abertos: C3-B1 e C3-B2.

- **[B] C3-B1:** o contador e o `verify` não bastam para a leitura concorrente. `DecideWithoutDrain` chama
  `ReadWordWithoutCaches` antes do dreno nos dois modos (`puller.cpp:122`, `:157`, `:474`). O `atomic_ref`
  protege apenas a leitura. Um release QMD na trás pode publicar a mesma palavra sem passar pelas notas da
  frente (`kepler_compute.cpp:176`, `query_cache.h:254`). A publicação usa `memcpy` e a carga não compartilha
  sua sincronização. O teste de página escrita pela GPU cobre escritas do buffer cache. Essa publicação ocorre fora dele. A leitura de
  um valor antigo e a suposição de monotonicidade podem ser relaxadas. Uma corrida de dados C++ viola
  `AGENTS.md` 5.2, inclusive em `verify`, que só compara depois. **Fecha quando:** a frente lê apenas bytes
  com publicação compatível ou drena antes desse acesso. Cubra QMD pendente nas duas políticas.
- **[B] C3-B2:** uma nota pode afirmar uma liberação em outro endereço de dispositivo. `OnBack` enfileira
  o endereço virtual, e `NoteReleaseForAcquires` traduz no momento da nota (`puller.cpp:85`, `:449`).
  `CounterReport` traduz de novo quando executa (`query_cache.h:290`). Se o VA da liberação passar de A para B
  nesse intervalo, um acquire feito por alias de A ainda acha a nota e `noted` retorna atendido. Esperar a
  posição da fila só confirma que o release para B foi executado. A sonda com `ReleaseNotes` e `Decide`
  confirmou o aceite nesse modelo de remap. **Fecha quando:** a nota só autoriza o acquire se a tradução usada
  pelo release for válida para ele, com teste de alias da página antiga após remap e controle sem remap.
- **[D] C3-D1:** o limite de 1 ms e os contadores continuam úteis para medir atraso e mudanças do valor em jogo
  após fechar a fronteira de memória. O padrão `drain` e o opt-in estão registrados.
- **Fora do diff:** o `command-list-harness` já consta quebrado no relato de 30.

**Rodou:** leitura dos quatro commits, chamadores e casos registrados. Uma sonda C++, com tradução simulada.
**Não rodou:** suítes e mutantes já relatados, MSVC, Vulkan e jogo. As rodadas de `verify` e `noted` aguardam os deltas.

### 29.12 Terceiros deltas de PD2-E4-B2, B3 e B5 (planejador, 2026-11-18; `bdb8e41d`, `a9e531e3`; não compilou no MSVC nem rodou em jogo)

- **B2 (`bdb8e41d`):** `CacheLockMark` segue cada trava de cache de `vk_rasterizer.cpp` (48 pontos) e toda espera
  pela render consulta a trava real (`NoteWaitInsideHalf`), não mais `Preparing()`. O scatter de storage alcança
  a render sem trava antes de `FlushStorageWrites` (contado). Alarme "E waited for R holding a cache lock", 0.
  **Deixa:** trava nova sem o marcador só se pega em revisão.
- **B3 (mesmo commit; não deu para separar barato):** `Scheduler::Wait` com tick no teto chama `ProgressCap` (a
  trás fora da preparação e a render em pacote emprestado publicam o teto); o que não move o teto é contado
  ("waits that could not move the cap", 0). Dentro da metade, a retirada do multi-range no limite vai para uma
  lista de transbordo em vez de esperar ("storage retirements deferred"). Sem mutante de `Scheduler::Wait` (não
  compila no harness); só o modelo.
- **B5 (`a9e531e3`):** `GuardStreamWrite` lê a geração de mapeamento antes de `RefreshPools` e depois da busca da
  página; se andou ou está ímpar (remap em curso), alcança a render antes da escrita ("guard retried after a
  remap"). **Deixa declarada:** a janela entre a segunda leitura e a cópia em si, sem caso em jogo.
- O contador "E at the scheduler while preparing" de 29.8 não existe mais: virou o alarme de espera sob trava.
- **Rodou:** frame-stats 367 ×3 (TSan), back-stats 35; 3 mutantes novos mortos; msvc-check 0 achados, também com
  `--all-lines` em 5 unidades. **Não rodou:** build real, jogo.

### 29.13 Parecer dos terceiros deltas de E4 sobre `1b08f48a` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] abertos: PD2-E4-B2, B3 e B5.

- **[B] PD2-E4-B2:** o scatter agora alcança R fora da trava e o alarme acompanha o mutex. A regra ainda não
  cobre a sincronização do próprio buffer. Em precisão `Accurate`, `FindBuffer` chama `SynchronizeBufferWrites`
  para um buffer existente (`buffer_cache.h:2309`). A metade E usa esse caminho ao preparar segmentos de storage
  (`buffer_cache.h:1432`) sob `buffer_cache.mutex`. Se o tick ocupado chegar ao teto, `Scheduler::Wait` chama
  `ProgressCap → CatchUpRender`. Se R estiver no dreno de queries, ele precisa do mesmo mutex. O marcador registra
  a espera. A chamada continua até a espera bloqueante. **Fecha quando:** a sincronização de buffer em `Accurate` chega à espera sem o
  mutex ou o draw é emprestado antes de tomá-lo. Cubra buffer com escrita pendente e R no dreno de queries.
- **[B] PD2-E4-B3:** adiar a retirada sob pressão elimina o laço anterior. A regra nova ainda publica um teto
  cedo demais: `ProgressCap` toma `PostedPublished() == PlayingNumber()` como prova de empréstimo
  (`vk_rasterizer.cpp:1216`). A mesma igualdade vale no último draw postado. `PlayDraw` chama
  `PrepareCounter` antes do replay. Sob pressão, `PrepareCounter` chama `Finish`, que submete e chama `Wait`
  (`vk_query_cache.cpp:237`, `vk_scheduler.cpp:84`). `ProgressCap` pode publicar o tick aberto seguinte e `Wait`
  submetê-lo antes do replay. A sonda com `CappedTicks` liberou o tick antigo nessa ordem. **Fecha quando:**
  R só publica tendo concluído os comandos que usam todos os ticks cobertos. Distinga pacote emprestado do
  último postado e cubra `Finish` no último postado antes do replay.
- **[B] PD2-E4-B5:** a janela depois da segunda leitura pode ficar como **[D] PD2-E4-D3**, resíduo declarado da
  política opcional. O contador atual só observa remaps durante a checagem. Há um erro independente na checagem:
  `MapGeneration` começa em 1 e soma um na entrada e um na saída (`map_generation.h:35`, `:63`). `GuardStable`
  aceita somente pares (`render_pages.h:104`). Assim, uma geração estável ímpar drena a cada guarda, e um remap
  em andamento pode passar como estável. A sonda com os dois helpers reais confirmou as duas direções.
  **Fecha quando:** a guarda reconhece estado estável conforme o produtor da geração. Cubra valores lidos de
  `MapGeneration` antes, dentro e depois do remap. A evidência de B5 não se reduz à janela declarada.
- **[D] PD2-E4-D1, mantida:** medir a segunda busca de pipeline na rodada do lote.
- **Fora do diff:** nada com efeito independente no veredito.

**Rodou:** leitura dos dois deltas e seus chamadores. Duas sondas C++ em uma execução, com helpers reais e
submissão simulada. **Não rodou:** suítes e mutantes já registrados, build MSVC, Vulkan e jogo. A rodada
com `render_thread=on` aguarda os bloqueios.

### 29.14 Quartos deltas de PD2-E4-B5, B3 e B2 (planejador, 2026-11-18; `9b7257a4`, `7a23c4d1`, `a71c5dc7`; só testes dirigidos, a pedido do usuário)

- **B5 (`9b7257a4`):** `MapGeneration::Stable` fica junto do produtor (estável é ímpar); `GuardStable` o chama. A
  janela depois da segunda leitura é a deixa PD2-E4-D3.
- **B3 (`7a23c4d1`):** `RenderCap` guarda estado explícito: `LentBody` no corpo emprestado e `Played::Done` depois
  de o draw ser gravado; a render só publica teto num corpo emprestado ou no último postado já reproduzido. Um
  `Finish` antes do replay cai no alarme "waits that could not move the cap".
- **B2 (`a71c5dc7`):** motivo novo de empréstimo "accurate buffer sync": com fences em `Accurate` (a mesma
  configuração que `FindBuffer` lê), todo draw é emprestado, e `on` vira `lent` na prática, contado. Esperas
  alcançáveis na metade da trás sob trava, levantadas por leitura: fila de descritores (alcança antes), sync de
  buffer (emprestado), conversão de índice (emprestado), tabelas de handle em buffer (emprestado), retirada do
  multi-range (adiada), scatter (alcança antes). Espera nova só se pega pelo alarme.
- **Rodou:** só os casos novos (`[render-pages-b5]`, `[render-cap-b3]`, `[render-lend-b2]`) e os controles das
  tags tocadas; mutantes 4+3+1 mortos; msvc-check 0 achados nos arquivos tocados. **Não rodou:** as baterias
  inteiras de frame-stats e back-stats (dispensadas pelo usuário nesta rodada), build real, jogo.

