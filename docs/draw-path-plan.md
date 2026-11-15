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
| GW | medida: esperas de GPU fora da trás por origem e leituras do jogo que esperam a GPU | `aberto`; ao codador depois do protótipo de E2a | 13 |
| MD | leituras de memória de macro sem o dreno (desenho próprio) | `em desenho`; antes, a simulação MD-0 (14.1), ao codador junto com GW | 14 |

## 1. Problema (medido; Ocarina parado na sacada, `dev` `3e19b3f`, partida `105948`, uma partida)

- A trás trabalha ~42 ms num quadro de 51 ms: **preparar o draw 19,9 ms** (7,96 µs × 2.521 draws) e **aplicar
  escritas de registrador 10,3 ms** (~45 escritas de macro por draw); clear 4,4, compute 3,6, upload inline 2,7.
- No draw, em µs: ler handles 1,50; resolver views 1,13; ligar uniformes 1,12; localizar buffers 0,89; storage 0,80;
  descritores de imagem 0,56; invalidações acumuladas 0,55; o resto 1,41.
- A cadeia frente/trás é quase serial (`perf-ledger.md` 8.5): cada microssegundo da trás entra no quadro. A referência
  faz o mesmo trabalho com ~10,4 µs por draw contra 15 a 17 aqui (`perf-ledger.md` 2, "Noite de 2026-11-12").
- **Varia com a cena e com o jogo:** as tabelas de handle repetem os bytes em 100% dos downloads na sacada e em 0% na
  cabana (`findings.md`); o FE liga bancos de ~2.950 entradas. Nenhuma decisão daqui se apoia num jogo só.

## 2. O que existe e o que falta

Base conferida em `2c04ac55` (leitura estática, sem execução):

- `TextureCache::VisitImageView`, em `texture_cache.h`, lê a TIC, consulta/cria a view e chama `PrepareImageView`.
  A preparação delega a `PrepareImage`; a separação existe como funções, mas a resolução ainda dispara o efeito.
- `GraphicsPipeline::ConfigureImpl`, em `vk_graphics_pipeline.cpp`, coordena caches, barreira pós-cópia, atualização
  dos alvos e `CheckFeedbackLoop`. A chamada de `draw_coherence.Note` recebe hashes calculados nesse adaptador.
- `draw_path_stats.h` já recebe valores e hashes sem conhecer Vulkan nem a função de hash. DP0 amplia esse núcleo;
  `src/tests/video_core/draw_path_stats.cpp` e `tools/frame-stats-harness` já o exercitam.
- `Common::SlotId`, em `common/slot_vector.h`, guarda índice, sem geração. DP1 precisa ampliar o armazenamento existente
  de identidade, mantendo os caches como donos; não abre um gerenciador de recursos paralelo.
- `MapGeneration`, em `map_generation.h`, carimba resultados derivados do mapeamento, mas documenta que **não elimina
  a corrida herdada** entre escrita e leitura da tabela. Igualdade de geração não prova segurança de um ponteiro.

O levantamento anterior de memos está em `speed-round.md` V10.2: derivar custa mesmo quando comparar acerta. É hipótese
que a geração global de texturas invalide demais; DP0 mede. Os dez fatos distintos (bytes, descritor, mapeamento, vida
na GPU, dependência, processamento, conclusão, publicação, invalidação e aposentadoria) de
`future-optimizations-plan.md` 1 continuam distintos neste desenho.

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

## 5. Escritas de registrador em bloco (DP5)

O pré-desenho e as cinco provas pedidas estão em `ocarina-walk-design.md` 5 ("Escritas de macro em bloco"): a frente
junta as escritas de macro seguidas a registradores sem efeito de escrita numa entrada; a trás aplica sombra e flags
de sujeira de cada uma, em ordem, sem chamada virtual nem o `switch`. Gatilhos continuam um a um. Comandos continuam
exatos. O tamanho sai de DP0: escritas por macro, parcela fora da máscara de execução, tamanho das corridas e
nanossegundos por entrada sem o que ela dispara (linhas `Front macro writes` e `Back thread ring by engine`).

Aplicação das fronteiras propostas: classificar métodos reaproveita `front_method_class.h`; a frente monta dados de
escritas, sem consultar caches/scheduler; o anel transporta o bloco; a trás aplica sombra, dirty e efeitos na ordem
original. O desenho fechado define quem possui o bloco até o consumo e como ele é reutilizado. O núcleo que decide
se uma corrida pode ser agrupada recebe métodos/valores; não inclui `GpuSplit`, motor concreto ou Vulkan. A extração
não muda os donos das threads nem transforma gatilho em escrita simples.

## 6. Custos fixos por draw (DP4 e DP6)

Cada item fica no dono existente; o caso de uso só recebe o resultado. Nenhum filtro ou memo cria outra autoridade
para dizer se memória está em dia, nem presume que uma nova alocação Vulkan preserva endereço antigo.

- **`FlushCaching`:** 58 mil lotes por segundo, cada um com duas travas. Se a linha `Flush caching batches by origin`
  mostrar que a maioria não toca imagem nem buffer registrado, um filtro negativo por página (o padrão de CQ4) antes
  das travas.
- **Uniformes:** cópia pulada quando os bytes são os da última cópia da mesma posição (linha `Fast uniform copies`,
  campo `fast uniform bytes`); se o memo de binding falha por endereço novo, cache de tradução do endereço
  (`gpu-contract-inventory.md` 7.9.37, P5).
- **Chave do pipeline** recalculada só quando um registrador dela muda (`perf-ledger.md` 8.4, E4): risco de imagem, entra
  com a comparação das duas chaves no modo `verify`.
- **LRU** tocada uma vez por quadro (E7), se preservar a política de retenção do cache; não é regra do núcleo do draw.
  Fatos fixos por pipeline calculados na criação (E6, CQ6), junto de DP2.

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

### 11.2 Relato: a espera da trava por núcleo (codador, 2026-11-15; `717878bf..1e6c58a7`)

```text
Item: 11.1. Commits: `717878bf..1e6c58a7` (1 código; este relato em commit próprio). Relato: `draw-path-plan.md` 11.2.
Harnesses: back-stats-harness 18 casos / 643 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12; 1 asserção
  falha, a da base (`PrepareCounter ... outside the level (basic)`, `perf-report`); base 16 casos / 638 asserções, a mesma
  falha. Os 2 casos novos rodam também num processo filho com a variável ligada: 4 asserções no pai, 56 no filho.
  storage-cache-harness: 32 casos, 9 execuções do build otimizado (stats off/on/verify × 3 ordens) verdes; os builds
  ASan não fecharam (disco da sessão cheio, `ld`). command-list-harness: não compila na base (`dma_pusher.cpp`, fmt 9).
Mutações: 15 de 15 derrubadas por asserção (9 em `back_thread_stats.h`, 6 em `.cpp`); controle 0 de 17 casos falhando
  (o `perf-report`, falha da base, fora do controle); as 16 mutações antigas continuam derrubadas (31 no total).
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s). Com -Dslots= -Dsignals=public -Demit= (clang à mão, o msvc-check não aceita defines): `back_thread_stats.h` limpo; `memory.cpp` só com os 7 erros da base (`slots` em `device_memory_manager.h` e `contiguous_run_cache.h`); `back_thread_stats.cpp` usa `emit` como nome local (da base).
Não compilou na nuvem: `core/memory.cpp` no build do projeto (o msvc-check o analisou), `vk_rasterizer.cpp` (não mudou).
Só o Windows confirma: o nível completo imprime a linha com números nas partidas do FE e do Ocarina; a soma das
  células `OnCPUWrite` das linhas bate com `Cache locks: OnCPUWrite` (menos a trava do draw); o nível 1 não paga a sonda.
Custo esperado: caminho por escrita do convidado (`HandleRasterizerWrite`, `HandleRasterizerDownload`,
  `InvalidateGPUMemory`) e por trava de cache fora do draw. Sem o nível completo: uma leitura de `probe_lines` e um
  salto por chamada; nada medido no jogo.
Lacunas locais decididas: grupo `held` e nível completo para a linha; nota do núcleo em `thread_local u32 guest_core`
  em `back_thread_stats.h` (padrão `NUM_CPU_CORES` = "outras threads"), escrita por `NoteGuestCore` nas três funções
  de `memory.cpp` que levam a um bloqueio; balde decidido pelo endereço do contador no `LockTimer`; o teste roda num filho.
Parei por: fim da entrega.
```

Texto exato da linha (`NUM_CPU_CORES` = 6; células `núcleo contagem/s µs/s | contagem/s µs/s`, OnCPUWrite antes da barra):

```text
Lock waits by guest core (11.1; OnCPUWrite | other): core 0 0/s 0 us/s | 0/s 0 us/s; core 1 0/s 0 us/s | 0/s 0 us/s; core 2 3/s 1000 us/s | 7/s 2000 us/s; core 3 0/s 0 us/s | 0/s 0 us/s; core 4 0/s 0 us/s | 0/s 0 us/s; core 5 0/s 0 us/s | 0/s 0 us/s; other threads 11/s 500 us/s | 13/s 3000 us/s
```

- **Núcleo sem estado de outra thread:** a trava é tomada na própria thread do núcleo, dentro de `HandleRasterizerWrite`,
  `HandleRasterizerDownload` ou `InvalidateGPUMemory`; a nota é da thread e só ela a lê. Thread que nunca passou por elas
  (GPU, trás, serviços) fica em "other threads". Verificado no código (`OnCPUWrite` de `vk_rasterizer.cpp` roda no
  chamador); não verificado em execução.
- **Fora das células:** a trava da thread do draw (balde `draw thread outside draws`) e `cached writes`; as células
  somam só os baldes `OnCPUWrite` e `other` da linha `Cache locks`, menos o que a thread do draw tomou.
- **Modo de uma só thread (`is_multicore` falso):** a thread única traz o núcleo atual por `GetCurrentHostThreadID`;
  a nota é refeita a cada chamada, então segue a troca de núcleo. Não medido.
- **`back-thread-split-plan.md` 3.29 ponto 3:** a tabela de linhas é datada e já não lista as linhas da V10.3; não foi
  tocada (índice de linhas, se o planejador quiser, fica para o fechamento).
- **Surpresa:** `mutants.py` não roda na base (o controle cobra o caso `perf-report`, que falha na base); a rodada de
  mutações pulou esse caso só no ambiente. A variável `mode` é `const` lida na partida, então os casos que precisam do
  cronômetro ligado reexecutam o próprio binário por tag (`[lock-by-core]`).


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

## 14. MD: leituras de memória de macro sem o dreno (planejador, 2026-11-15; desenho próprio, em rascunho; a versão anterior está no registro)

Direção do usuário (2026-11-15): desenho próprio, sem seguir os forks; eles e os logs servem de leitura. A referência
(Fritchii `v5.8.4`, `FrontDmaRead`) descreve o mesmo problema ("the front and the back took turns") e não é copiada:
lá a frente consulta caches com a trás rodando, o que aqui não se faz (`AGENTS.md` 4).

**Problema (verificado no código, medido em 7.5):** a macro nativa lê memória por FIFO DMA e a frente faz
`split.Drain` antes de **cada** leitura (`Maxwell3D::FrontRunMacro`, `memory_read`): ~1.250 por quadro no Ocarina. O
valor exato de uma leitura é o da memória do jogo depois de (a) tudo o que foi mandado antes ter rodado na trás e
(b) os caches terem descarregado o que guardam da faixa.

**Ideia do mecanismo (a fechar depois da medida abaixo).** Só a frente decide, com dados dela:
1. **Posições do anel:** cada entrada mandada tem posição (`GpuSplit::write_position`); a trás publica até onde rodou
   (`consumed`). Já existem, e a espera até uma posição também (`WaitListCut`).
2. **Escritas anotadas pela frente:** o que uma entrada escreve na memória do jogo quando a frente sabe a faixa: palavra
   de upload de uniforme (`cb_data`: endereço do buffer mais o offset, com o valor) e report
   (`report_semaphore.query`: 16 bytes no endereço do report). Entrada que escreve sem a frente saber onde (outros
   motores, upload inline não linear, chamadas adiadas que escrevem) é escritor sem faixa. Dispatch de compute é
   escritor de caches, com faixas que só a trás conhece.
3. **Foto por página:** numa leitura drenada como hoje, a frente descarrega as páginas inteiras lidas (buffers e
   reports pendentes) e guarda a posição. Uma leitura seguinte da mesma página não drena se nada mandado desde a foto
   pode mudar os bytes lidos; se o que pode mudar é só upload de uniforme que cobre todas as palavras lidas, o valor
   vem do próprio upload (encaminhamento).
4. **Draws.** A pergunta que decide o ganho: um draw mandado depois da foto conta como escritor? No hardware a macro
   lê a memória quando o processador de comandos passa por ela, sem esperar o pipeline dos draws anteriores; shader que
   escreve storage só é visto por uma macro depois de uma espera de nível de host. Tratar o draw como não escritor é
   fiel a esse modelo (hipótese: não foi provado em hardware). A alternativa estrita prova por programa que o draw não
   escreve memória (fato publicado pela trás, chaveado pelos endereços de programa que a frente conhece), e trata
   alvo de render pela faixa dos registradores.
5. **Conferência:** um modo que, no acerto, também drena, relê e conta diferença, e a política
   `macro_memory_reads = drain | snapshot` com `drain` selecionável.

### 14.1 MD-0: simulação na frente, antes do mecanismo (classe localizada, só estatística)

Como o DP0: mede quantas leituras dispensariam o dreno sob cada regra, sem mudar nenhuma leitura (todas continuam
drenando). Uma linha nova, nível completo, com a sonda só quando a linha é impressa (`BackStats::Probes`).

- **Estado, só da frente:** por página de 4 KiB lida, a posição da foto simulada; uma tabela de mapeamento direto,
  de tamanho fixo, da última escrita anotada por palavra de 4 bytes (posição e tipo: upload de uniforme ou report);
  as posições do último dispatch de compute, do último escritor sem faixa, do último draw e da última chamada adiada
  ainda não classificada. Endereços no espaço da GPU do canal (a simulação declara que não resolve apelidos).
- **A cada leitura de macro** (N palavras num endereço), a primeira razão que valer, nesta ordem: sem foto da página;
  escritor sem faixa desde a foto; dispatch desde a foto; colisão na tabela; escrita anotada sobre as palavras lidas
  que não seja upload cobrindo todas (inclui report); todas as palavras cobertas por upload desde a foto
  (**encaminhável**); nada (**acerto**). O acerto e o encaminhável saem separados em "com draw mandado desde a foto" e
  "sem", e em "com chamada adiada não classificada desde a foto" e "sem". Toda razão que não é acerto nem
  encaminhável refaz a foto das páginas lidas na posição atual.
- **Onde anotar:** `FrontWrite` e `FrontCallMultiMethod` (`cb_data`, report, draw pendente), a troca de motor em
  `GpuSplit::SwitchEngine` (o que foi mandado a outro motor: compute como dispatch, os demais como sem faixa) e
  `Defer`/`DeferFunction`. O relato lista cada lugar que chama `Defer` e `DeferFunction`, com o que a função adiada faz
  à memória do jogo (escreve, descarrega cache, nada), lido no código: é a tabela que o mecanismo vai precisar.
- **Linha:** leituras por segundo e palavras por leitura; páginas com foto; por segundo, cada razão; acertos e
  encaminháveis nas quatro combinações; uploads e reports anotados por segundo.
- **Custo declarado:** com a linha desligada, uma leitura de booleano por entrada anotável da frente; ligada, uma
  inserção na tabela por palavra de upload (400 a 530 mil/s).
- **Pare se:** anotar exigir estado da trás ou de cache; ou a posição do anel não estiver disponível no ponto.

**O que a simulação decide:** se "acerto sem draw" for pequeno e "acerto com draw" grande, o item depende da regra 4
dos draws, e ela vai ao usuário e ao revisor com os dois números; se o encaminhável for grande, ele sozinho é uma
primeira etapa só da frente, exata sem hipótese.
