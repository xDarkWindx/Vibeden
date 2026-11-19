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
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional (26.2); PD-2 E1–E3 `aprovado`; E4 `entregue` (7º delta, B8 em revisão, 29.20); **E4e (`handle_tables`) `entregue` (31.1, sem revisão do diff); E5 (`CatchUpRender`/pacotes não-draw) em `desenho fechado` (32)** | 24, 29, 31, 32 |
| C-3 | acquire respondido sem dreno (`acquire_answer`) e políticas `front_publish` / `quiet` | `verify` 0/0/0/0 e `noted` −3,1 ms em `71204fc` (30.7); `back-idle` −4,8 ms; `quiet` −2,0 ms; previsão de QMD na frente `retirado` (0–3/s); virada dos 3 padrões no `dev` em `inbox/coder.md` (Parte 1) | 27.1, 30–30.7 |
| CLH | conserto do `command-list-harness` no `dev` | `desenho fechado` (33); `inbox/coder.md` Parte 2 | 33 |
| AFF/JCLK | afinidade de threads da GPU (`gpu_thread_placement`) e `CNTPCT` inline no Dynarmic | `desenho fechado` (34); `inbox/coder.md` Partes 5 e 6 | 34 |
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

### 30.5 Parecer do segundo delta de C3-B2 sobre `1c5bc80` (revisor pelo usuário, 2026-11-18)

**Veredito:** C3-B2 fechado, por leitura do código: a liberação usa o mesmo endereço que autorizou a espera
(`puller.cpp`, a resposta do acquire). [B] abertos: nenhum. Falta a validação em `verify` (decisão em `plan.md` 4).

### 30.6 A trás publica as palavras de semáforo que suas liberações escrevem (planejador, 2026-11-19; três commits `acquire answer from the words the back published`..`puller: acquire_answer answers from the words the back published`; padrão `drain`; revisão devida; só testes dirigidos)

- **Por que:** medido no Zelda (log `205341`, `62ffef9a`): acquires custam 441 ms/s de espera da frente, e os
  acquires prontos depois do dreno foram liberados por QMD 280/s, QMD add 635/s, report 3D 119/s, sem origem 412/s;
  **puller 0/s**. O `noted` de 30 só anotava o puller: respondia 0/s neste jogo.
- **Regra (`engines/acquire_answer.h`, `PublishedWords`, `Decide`):** a trás publica, numa tabela de escritor único
  com atômicos, o valor e a posição de cada palavra de semáforo que uma liberação sua escreve (payload do cache de
  queries: puller, report 3D, QMD release, DMA; e o QMD add), pela chave do endereço de dispositivo escrito. A
  frente responde o acquire GEQUAL por esse valor publicado, sem ler memória do jogo, e faz a próxima lista esperar
  a posição publicada. Liberação anotada na fila continua decidindo antes.
- **Não segue o `FrontQmdView` do xLichx:** o nosso escalonador lê o descritor quando o QMD roda (o SDK o corrige
  enquanto espera); prever na frente pediria ler descritores adiantados. **Não respondido:** QMD ainda na fila,
  contado em "no queued release while compute was queued".
- **Deixa declarada:** a tabela não vê escrita da CPU do jogo nem escritores que não publicam; palavra que só
  avança. `verify` conta `wrong` e `decreased` e loga as primeiras.
- **"Sem origem" da estatística:** tabela de 1.024 células por endereço virtual, só dos produtores que anotam; cai
  ali o report sem liberação, alias da página, colisão e a CPU do jogo (hipótese: a maior parte).
- **Rodou:** `[acquire-answer]` 15 casos (`-O1`, TSan), caso do back-stats, 47 mutantes mortos, msvc-check 0
  achados. **Não rodou:** ganchos do `query_cache.h` e laço da trás sem harness; baterias; build real; jogo.

### 29.16 Parecer sobre `843d909a` e quintos deltas de E4 (revisor pelo usuário, planejador; 2026-11-18; `81ff3b9`..`2626d6b`; só testes dirigidos)

Parecer (revisor, levado pelo usuário; verificações dirigidas com trechos do código real, Vulkan simulado; efeito em
jogo não validado), conferido pelo planejador no código, e o que entrou:

- **PD2-E4-B6 [B], primeiro Clear com alvo antigo:** antes do primeiro `Lend`/`Post`, `OnLender()` era falso e
  `CatchUpRender` saía sem `SyncViewEngine`; o cache de texturas lê a engine de visão desde `AttachViewEngine`.
  **Delta:** `Channel::AdoptLender` no `BindChannel` do rasterizador (a thread que faz o bind é a que desenha:
  `Scheduler::BindChannel` adia o bind para a trás do split). Caso `[render-lender]`.
- **PD2-E4-B7 [B], último draw gravado e não enviado:** `MaybeSubmitAfterPlay` segurado (E entre o `Post` e
  `prepare.End()`, ou pacote posterior) não contava o draw; com `draw_counter` em 0, `FlushCommands` saía antes de
  `RecordedSinceSubmit`. **Delta:** o envio segurado conta o draw (R é dono do contador enquanto toca; E só o lê depois
  de alcançar R). Fiação no rasterizador, sem caso na nuvem.
- **PD2-E4-B8 [B], terceira thread no scheduler com R ociosa:** a conferência só contava com R tocando um pacote.
  **Delta:** em `on`, conta toda entrada de quem não é E nem R, desde que E seja conhecida; alarme na linha
  `Render thread` ("third thread"), com nome e entrada no log. A corrida em si (o `Composite` por ação de syncpoint)
  continua a do inventário 7.8 (`backlog.md`), também em `off`; medido antes: `Composite off-owner: 0` no FE e no
  Ocarina (`gpu-contract-inventory.md` 7.8). **Sai** do modo `on` com o contador acima de zero numa cena.
- **[D] PD2-E4-D4, `WaitListCut` sem a espera da render quando a trás já passou o corte: mantida.** Motivo (leitura,
  hipótese): o que a frente lê depois do corte é memória escrita pela CPU da trás (já rodou) ou pela GPU (exige uma
  espera de fence, que na trás alcança R pelo portão do scheduler); a gravação em R não escreve memória do jogo. Cai com
  divergência de palavras de command list (`cut`) em `on` atribuível ao corte.
- **[D] PD2-E4-D5, banco de queries concluído recusado sob o teto: corrigida.** Os bancos são carimbados por quem grava,
  no momento em que grava: `IsDead` usa `Scheduler::IsFreeOnDevice` (a resposta do dispositivo, sem teto). Igual a
  `IsFree` fora de `on`. Sem caso na nuvem.

**Rodou:** `[render-thread]` 21 casos e a bateria de frame-stats (374 casos) em O2, TSan e ASan; mutantes
`third-includes-lender`, `third-only-while-playing`, `third-without-lender`, `adopt-no-identity`,
`adopt-not-published`, `lend-not-published` mortos; msvc-check 0 achados (também com `--all-lines` em
`vk_rasterizer.cpp` e `vk_query_cache.cpp`). **Não rodou:** a fiação de B6, B7 e D5 (rasterizador, scheduler e cache de
queries não têm harness), build MSVC real, jogo.

### 29.17 Parecer dos quintos deltas e sexto delta de B6 a B8 (revisor pelo usuário, planejador; 2026-11-18; só testes dirigidos)

**Parecer sobre `1c5bc80` (revisor):** B6 a B8 continuam bloqueados. Quando a GPU passa os métodos à `GPUBack` sem
trocar de canal, `GPU::BindChannel` pula o bind: a thread nova fica sem a identidade de E até o primeiro draw. E, com o
bind forçado por outro canal, a thread antiga continua reconhecida como E (`thread_local` por thread). Os dois casos foram
confirmados em teste dirigido. Fecha quando E acompanhar a troca de thread, inclusive com o canal igual.

**Delta (planejador):** E é um token por canal (`Channel::AdoptLender` guarda o `Detail::ThreadToken` da thread, que
nunca se reusa): marcar uma thread desmarca a anterior. O split chama `RenderThread::TakeDrawThread` onde a thread dos
métodos muda: no início da `GPUBack` e na frente depois do `join` (fora do fim de sessão); o rasterizador instala o
gancho com a thread de render e o tira no destrutor. O bind continua marcando. A passagem é ordenada pela criação da
thread e pelo `join`, então o estado de E (`next_number`) vai junto. Caso novo `[render-lender]` com frente, trás e
volta no mesmo canal.

**Rodou:** frame-stats 375 casos em O2, TSan e ASan; a bateria inteira de mutantes do `render_thread.h` (o contrato do
header mudou), com os 9 das linhas tocadas mortos; um sobrevivente anterior a este delta (`capped-unstamped-not-free`,
também em `1c5bc80`: o caso só perguntava o tick 0 com o teto desarmado) morto com uma checagem a mais; back-stats; msvc-check 0 achados (`--all-lines` em `vk_rasterizer.cpp`
e `gpu_split.cpp`). **Não rodou:** a chamada no `gpu_split.cpp` e a instalação no rasterizador (sem harness), build MSVC
real, jogo.

### 29.18 Primeiras partidas com `render_thread=on` (planejador, 2026-11-18; `logs/2026-11-18-e4-on-62ffef9/`; Zelda na sacada, nível 1, uma partida)

- **Caminho até rodar:** três defeitos de arranque (banco de queries nunca usado sob o teto, a thread de fences
  despachando o chunk, teto armado antes do primeiro post), depois 1 FPS (cada draw emprestado esperava o teto mais
  novo: 3 a 5 ms na render), corrigido pelo histórico de tetos (`c5c6fb57`): o emprestado voltou a ~25 µs.
- **Medido (`204954`, `62ffef9a`):** imagem certa; **65,0 ms por quadro (15,4 FPS)**, contra 49 a 52 ms sem a
  política nos guardados do mesmo dia (`2026-11-18-e1-9ebcd7b/`). **Pior, não melhor.** Trás ocupada 54,7 ms por
  quadro (84%); render ocupada 31,5%; frente esperando a trás 39,8 ms por quadro.
- **Por quê (medido na linha `Render thread`):** postados 31 mil/s, emprestados 12,6 mil/s (tabelas de handle 11,5
  mil, mesh 1 mil) e **a trás alcança a render 23 mil vezes/s** (~1.500 por quadro: os ~830 empréstimos e ~660
  entradas que ainda alcançam antes, as da E5). A trás corre à frente uns 2 draws e para; as duas threads quase
  não se sobrepõem e o quadro paga o trabalho das duas mais o da maquinaria (guarda de escrita 75 mil/s, visão).
- **Alarmes e deixas:** espera sob trava 0, teto sem progresso 0, leitura adiantada 0, pools 0, `two threads at
  once` 0. O contador de terceira thread (1,9 milhão) conta a frente depois de dreno completo com a render parada
  ("front caught R up at an entry" 0/s): não é corrida; a conferência precisa deixar de contar esse caso.
- **O que derrubaria a conclusão:** uma partida com os draws de tabela postados e as entradas da E5 postadas que
  ainda não ganhe. Até lá o padrão fica `off` e o modo não é ganho.


### 29.19 Parecer do sexto delta de E4 sobre `cbf345b1` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] aberto: PD2-E4-B8.

- **B6 e B7 fechados.** O início da `GPUBack` e a volta à `GPU` após dreno e join transferem o dono mesmo com
  o canal igual. O envio segurado conta o draw para o flush de ociosidade.
- **[B] PD2-E4-B8.** O alarme de terceira thread ainda conta a `GPU` quando ela usa o scheduler após um dreno
  completo. `CanResumeNativeAcquire` drena antes de liberar fences. Com as filas da trás e de render já
  vazias, `GateOnEngine` ainda chama `CheckThirdThread`, que só reconhece E e R. A sonda confirmou o alarme
  com E parada e R em dia. A partida de 29.18 registrou 1,9 milhão desses avisos.
  Fecha quando o alarme aceita a frente no intervalo protegido por dreno completo e continua acusando
  uma terceira thread fora desse intervalo. Cubra os dois casos no mesmo teste.
- **Fora do diff:** o `validation-log.md` tem marcadores de conflito publicados em `cbf345b1`.

**Rodou:** leitura da fiação e uma sonda C++ com `Channel` real e dreno da trás simulado.
**Não rodou:** Vulkan, MSVC e jogo nesta revisão.

### 29.20 Sétimo delta de E4: PD2-E4-B8 (planejador, 2026-11-19; `2ad9858`, sobre `a492f83`)

- **Correção (`render_thread.h`, `gpu_split.{h,cpp}`, `vk_rasterizer.cpp`):** `EnterFrontDrain()`/`LeaveFrontDrain()`/`OnFrontDrained()` em `thread_local` por thread (`front_thread && front_drained`). `GpuSplit::Drain` entra no intervalo depois de esperar E e `RenderThread::WaitForRenderAtDrain`; `GpuSplit::Commit`, `PublishFor`, `MaybeStart` e `Stop` saem dele (`WaitUntil` e `WaitListCut` não entram). Em `Channel::CheckThirdThread`, a frente dentro do intervalo só é aceita se `played >= posted_published` (lido nessa ordem, `acquire`) e `playing == 0`; qualquer outra thread (inclusive se chamar `EnterFrontDrain`) e a frente fora do intervalo ou com R atrasada continuam contadas. `~RasterizerVulkan` também limpa `SetOwnerCheck` quando `render_thread_on`.
- **Teste e mutantes (`tests/video_core/render_thread.cpp`, `render-thread-mutants.py`):** caso `[render-thread][owner-check][front-drain]` cobre frente antes do dreno, dentro do dreno (aceita), terceira thread concorrente (com e sem `EnterFrontDrain`), frente com R tocando pacote 2 e após `WaitForAllPosted`, e frente após `LeaveFrontDrain` (`owner_third == 5`); corrigido também `CHECK` concorrente no caso pré-existente do dreno da frente. 5 mutantes novos (`front-drain-*`).
- **Fora do diff de 29.19:** marcadores de conflito em `history/validation-log.md` removidos em `b2e68ba`.
- **Rodou:** `frame-stats-harness` 385 casos / 654.505 asserções em O2, ASan+UBSan e TSan; todos os 60 mutantes de `render-thread-mutants.py` mortos por asserção (controle 0/26; `gate-prepare-ignores-submit` sobreviveu numa rodada probabilística e morreu na reexecução); `msvc-check` 0 achados (3 verificados, 2 `not checked`: `gpu_split.cpp` e `vk_rasterizer.cpp`, sem Boost na nuvem).
- **Não rodou:** fiação em `gpu_split.cpp` e `vk_rasterizer.cpp` (sem harness na nuvem), build MSVC real, jogo.

### 30.7 Rodada das políticas em `71204fc` e virada de padrões no `dev` (planejador, 2026-11-19; `logs/2026-11-19-politicas-71204fc/`)

Cinco partidas no mesmo build (`71204fc`, Zelda na sacada, `EDEN_BACK_THREAD_STATS=1`, `Aggressive`, `Bc3`, `gpu_accuracy=Low`, `render_thread=off`; medido por `perf_report.py`):

- **Base (`223703`, 78..98 s, sd 1,4%):** 19,30 FPS, **51,8 / 51,5 / 59,0 ms**, 2.816 draws/q, frente 26,8 ms/q (3.300 drenos/s), trás 14,54 µs/draw, cauda 787/min >50 ms, `1% low` 6,6 FPS.
- **`acquire_answer=verify` (`224021`, conferência, não mede velocidade):** **0 erros na sessão inteira** (`late=0`, `unlanded=0`, `wrong=0`, `decreased=0`); ~875/s respondidos por publicação (`QMD` 469/s + `QMD add` 406/s; `3D report` 0/s).
- **`acquire_answer=noted` (`224356`, 76..96 s, sd 0,7%):** 20,52 FPS, **48,7 / 48,5 / 54,0 ms (−3,1 ms / −6,0%)**, 2.963 draws/q (+5,2%), frente 23,9 ms/q (**2.550 drenos/s, −23%**), trás 12,96 µs/draw, `1% low` 7,6 FPS. Sobras medidas: `not gequal` 1.498/s (515 novos + 983 polls), `not met` 1.065/s; `no queued release while compute was queued` 0–3/s (**retirada:** previsão de QMD na frente não se constrói).
- **`native_acquire_fences=quiet` (`224554`, 58..78 s, sd 7,6%):** 20,09 FPS, **49,8 / 47,8 / 60,4 ms (−2,0 ms média / −3,7 ms med)**; últimos 12 s (70..82 s) estáveis em 20,7 FPS e 60,9k draws/s (`1% low` 11,6 FPS).
- **`front_publish=back-idle` (`224731`, 50..70 s, sd 9,8%):** 21,28 FPS, **47,0 / 45,8 / 54,7 ms (−4,8 ms média / −5,7 ms med)**; `back_idle` agiu 16k–18k/s, cortando a pausa média da trás ociosa de 27,5 → 10,8 µs (sono 4% → 1%). Ressalva: janela automática ainda assentava (−19%, 678 quadros); 58..74 s fechou 22,2 FPS (`1% low` 11,4 FPS, 65,4k draws/s).
- **Decisão (Parte 1 em `inbox/coder.md`, classe mecânica):** virar os 3 padrões no `dev` (`front_publish=back-idle`, `acquire_answer=noted`, `native_acquire_fences=quiet`), mantendo `batch`, `drain` e `force` selecionáveis; atualizar `docs/env-switches.md` e `policy-harness` (`scenarios.py`). Antes do `main` permanecem devidos: revisão de `acquire_answer` (30.6), `acquire_answer=verify` no FE, conferência de imagem/FE/DK para `quiet` e A/B assentado de `back-idle`.
- **Estado (POL-FLIP, codador, 2026-11-19):** virados em `policy_registry.h` (`native_acquire_fences` 1→2, `acquire_answer` 0→1, `front_publish` 0→1); `force`, `drain` e `batch` continuam selecionáveis e o log diz a origem `default`. Testes e mutantes de `policy-harness` ajustados; `scenarios.py` não nomeia essas políticas e não mudou. Nenhuma lógica de política mudou.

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

### 31.1 Relato: tabelas de handle capturadas por E e consumidas por R (codador, 2026-11-19; `c1d0e40..d96f89e`)

```text
Item: PD2-E4e. Commits: `c1d0e40..d96f89e` (2 commits). Relato: `draw-path-plan.md` 31.1.
Harnesses: frame-stats: 386 casos / 654.559 asserções, O2, TSan e ASan+UBSan.
Mutações: 58 de 58 de `render-view-mutants.py` derrubadas por asserção (23 novas; bateria inteira, o header mudou); controle 0 de 21.
msvc-check: 6 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); `--all-lines` nos dois `vk_*`: 0.
Não compilou na nuvem: `vk_graphics_pipeline.cpp`, `vk_rasterizer.cpp` (só o msvc-check; sem harness).
Só o Windows confirma: Zelda na sacada, `verify` com `handle misses` e `handle words differing` em 0; `on` com `handle tables` perto de 0, o valor de `handle table GPU-modified` e imagem certa.
Custo esperado: em `on`, E copia por draw o bloco do array (FE: até ~8 KiB) e o span da tabela, resolve o registro e toma o mutex do buffer cache por tabela ou registro; R deixa de ler esses bytes. `off`/`lent`: nada. Medida no Zelda, a fazer.
Lacunas locais decididas: chave `DescriptorKey(stage, índice do descritor de textura)`; vetores reaproveitados no `PostedSlot`; o mutex do buffer cache só na consulta de cada faixa, com `CacheLockMark`; `HandleTables` vence `HandleTableGpuModified` no mesmo draw.
Parei por: fim da entrega.
```

- **Desvio:** em `Read`, tabela ou registro sem captura lança `Shader::RuntimeError` (miss contado, draw não desenhado, logado) em vez de baixar em R; array sem captura conta miss e lê a memória, como a palavra solta.
- **Lacuna decidida:** o que o caminho antigo lança ou afirma (raiz inválida ou não mapeada, faixa fora de ordem, exclusão inválida, `buffer_source` sem elementos, banco não ligado) empresta com `HandleTables`.
- **Hipótese (leitura):** pular `DownloadMemory` sobre faixa limpa não muda a imagem; o download só copia o que `gpu_modified_ranges` cruza, mas também limpa as marcas do `memory_tracker` na faixa, o que deixa de ocorrer em `on`.
- **Surpresa:** em `verify`, o draw com tabela passa a ser conferido; as palavras do programa de índice entram na captura (senão dariam miss). O corpo legado (`ConfigureImpl`) só confere palavras.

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

## 33. Conserto do `command-list-harness` no `dev` (CLH-FIX) (planejador, 2026-11-19; sobre `71204fc`)

- **Problema (verificado):** `tools/command-list-harness` é o único harness na nuvem que compila e integra `dma_pusher.cpp`, `gpu_split.cpp` e o `puller.cpp` extraído; está quebrado no `dev` desde `84c9e69c` (`speed-round.md` V1.3, `validation-log.md` 750 e 769) porque os fakes em `tools/command-list-harness/fakes/` ficaram para trás.
- **Escopo (classe localizada, só `tools/command-list-harness/`):** atualizar os fakes, `extract.py` e `integration.cpp` para o `dev` atual (incluindo `FrontState`, `acquire_answer`, `front_publish`, `Kind::MacroEnd` e `RenderThread::EnterFrontDrain/LeaveFrontDrain`) até `run.sh` passar em `o2`, `asan` e `tsan` (com `CMD_DIAG_CATCH_DIR`/`CMD_DIAG_INCLUDES` da nuvem) e `mutants.py` matar todos os mutantes. Não alterar `src/`; se achar defeito real em `src/`, parar e devolver ao planejador.

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.


