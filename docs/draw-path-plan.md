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
| E2a | escritas do jogo: a resposta "segurada" sem a trava dos caches | `em desenho` (rascunho para o revisor); medida por núcleo `entregue` (11.2); protótipo como experimento declarado, padrão `lock`, `com o codador` | 11 |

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

### 4.1 Três operações

1. **Resolver:** usa o construtor atual para obter a descrição lógica e capturar as entradas que a determinaram.
   Pode criar recursos pelo cache; não é puro. A extração separa os efeitos por uso hoje chamados na resolução.
2. **Validar:** compara as testemunhas com fatos observados válidos. Não grava comandos, não cria recurso, não toca
   LRU nem sincroniza dados; devolve acerto ou falta com motivo.
3. **Aplicar:** executa os efeitos deste uso com funções existentes: preparação de imagem, aliases, sincronização
   de buffer, marcação de escrita, feedback, barreiras, observadores e emissão no ponto original.

Acerto: observar, validar e aplicar. Falta ou `off`: resolver e aplicar. `verify` escolhe um resultado antes de aplicar
(4.5). Consultas de coerência que precisem de efeitos para obter bytes corretos pertencem ao contrato de leitura e
continuam na posição exigida; não são escondidas em validar.

Idempotência vale para operações "garanta que está em dia" dentro do mesmo contexto de uso; **não** autoriza repetir
emissão de draw, query, marcação ou evento. O desenho fechado inventaria a ordem por seção e confere se preparar um
alias ou buffer invalida uma referência: nesse caso ela é resolvida de novo antes de emitir, ou a seção não é guardada.
O inventário inclui `CheckFeedbackLoop`, barreiras e `DiscardWatch::ObserveGpuRead`; comparar payload não o substitui.

### 4.2 Testemunhas: o que um resultado guarda para poder ser validado

| Tipo | Guarda no núcleo | Fatos fornecidos pelo adaptador | Cobre |
| --- | --- | --- | --- |
| Estado | valores realmente lidos (bindings de cbuf, tabelas, limites, modos) | estado deste uso | mudança de registrador/binding |
| Memória | identidade do espaço, faixa, bytes copiados e identidade do mapeamento | bytes cuja leitura é válida e condição de coerência da faixa | escrita da CPU e produtor GPU registrado |
| Recurso | domínio, tipo, índice e geração, mais versão de conteúdo quando necessária | existência e carimbos do cache dono | destruição/reuso; mudança de conteúdo não é geração de slot |
| Versão | proveniência e versão exigida quando houver produtor GPU | versão disponível, conclusão e publicação pertinentes ao consumidor | produtor processado não equivale a bytes concluídos/publicados |
| Global | contexto raro pertinente (reescala, canal, limites) | contexto atual | mudança de modo |

- **O que não tem testemunha não é guardado**, contado por motivo. Hash serve à busca, nunca é prova de igualdade;
  aceitar um acerto exige comparação completa das entradas e identidades que a seção usou.
- `IsRegionGpuModified` continua filtro da autoridade atual; resultado negativo não substitui bytes nem testemunhas.
  Ponteiro de host, se memoizado, fica privado do adaptador; mapeamento e lifetime são conferidos **antes** de dereferir.
  A extração não promete corrigir a corrida herdada de `MapGeneration` (2); o fechamento deve mostrar leitura segura
  para o ponteiro retido, ou usar leitura/cópia pelo caminho existente sem reter esse ponteiro.
- **Versão consumida:** preserva-se a seleção de bytes do caminho atual. O contrato de leitura é o ponto de integração
  da regra de versão dos pontos de espera (`gpu-produced-data-plan.md` 15.17); não cria outra autoridade de coerência.
  Igualdade de bytes agora não prova que são a versão exigida pelo guest. Falta de proveniência necessária impede
  guardar; DP2 não se declara conserto do defeito do Bananza nem exatidão além do caminho atual.
- **DP1:** cache possui geração sob a trava existente; trás consulta com os locks de hoje, na ordem de hoje. Definir
  incremento no descarte/reuso, reset de cache/canal e wrap no desenho fechado. Antes de repetir uma identidade,
  invalidar seus consumidores; geração não é fence e não mantém recurso vivo na GPU. Os 4 bytes por slot são proposta
  a confirmar; aposentadoria da GPU continua no mecanismo existente.

### 4.3 Onde mora e como é achado

A composição associa ao pipeline um bloco contíguo de pacotes lógicos, sem exigir que o núcleo inclua a classe do
pipeline. O pipeline possui o armazenamento; os caches possuem os recursos. Referência guardada não impede despejo.
Os artefatos Vulkan ficam no adaptador, com lifetime próprio; destruir o pacote não antecipa liberação na GPU.

Primeira tentativa: último uso do mesmo pipeline. DP0 decide se N posições por hash de seletores pagam o custo;
colisão sempre confere entradas. Antes de implementar, fechar capacidade por seção, teto por pipeline **e sessão**,
limite de bytes capturados, crescimento e despejo. Ao exceder, caminho atual com motivo contado, sem alocação
inesperada por draw. O bloco pode nascer no primeiro uso e ser reutilizado; não usa frame allocator para dados que
precisam sobreviver ao quadro. Layout AoS/SoA é escolha por acesso medido, não exigência de ECS.

### 4.4 Seções independentes

Texturas (handles, views e samplers: 3,19 µs hoje), storage (0,80), buffers (parte de 0,89) e uniformes (1,12).
Cada seção tem testemunhas próprias; uniformes mudarem não derruba texturas. Não se mistura metade velha com metade
nova dentro de uma seção. Dependência cruzada real (buffer que contém handles, alias, mapeamento) é registrada e
invalida todos os resultados afetados; seção independente não significa coerência independente.

### 4.5 Conferência e contadores

- `draw_packets=verify`: no acerto, recalcula pelo construtor de referência sobre entradas equivalentes e compara
  referências, bindings e conteúdo lógico; artefatos Vulkan têm comparação no adaptador. Efeitos por uso e emissão
  executam **uma vez**, com o resultado escolhido. Se a referência não puder ser separada dos efeitos, essa seção
  não entra até existir um procedimento diferencial que preserve a ordem sem duplicá-los.
- Divergência: usa o resultado novo, conta e registra (pipeline, seção, testemunha), desliga a retenção daquele pipeline
  até o fim da sessão. Falta por primeiro uso, testemunha, limite, despejo e não guardável tem motivo distinto.
- Testes no núcleo real: comparação de bytes, colisão de hash, gerações, reuso/reset/wrap, limites e invalidação
  cruzada. Oráculo diferencial em sequências com escritas; adaptadores falsos conferem ordem e quantidade de efeitos,
  incluindo acerto, falta e `verify`. Casos dos adaptadores reais e imagem no Windows cobrem a fiação que o núcleo não vê.
- Reaproveitar harnesses da seção 2; casos novos derrubados por mutação. TSan cobre acessos concorrentes reais de
  publicação/adaptadores quando existirem; rodar só o validador puro não prova ausência de corrida na integração.

### 4.6 Política

`draw_packets = off | on | verify` (L4), entregue à composição como valor. Padrão inicial `off`. Passa a `on` no `dev`
quando, nos quatro jogos de referência, `verify` der zero divergência, imagem/workload equivalentes e a sacada mostrar
ganho acima do ruído; A/B devido antes do `main`. A comparação é exata quanto às entradas observadas, com as limitações
do caminho atual descritas em 4.2. Confiar só em época em vez de comparar bytes, se a medida pedir, exige mitigação de
`AGENTS.md` 4.1, com nome que diga o que pula; comandos continuam exatos em todos os modos.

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

### 7.1 DP0, simulação: especificação (planejador, 2026-11-14; classe localizada, só estatística; sobre `2eee4220`)

- **Problema (verificado):** a linha `Draw coherence` (`draw_path_stats.h`, `vk_graphics_pipeline.cpp`) compara o draw só
  com o último uso do mesmo pipeline; não diz se guardar 2, 4 ou 8 resultados por pipeline acertaria mais, nem se o
  acerto se repete de um quadro para o outro.
- **Mecanismo:** (1) por pipeline e por campo (`handle words`, `view and sampler ids`, `uniform bindings`, `storage
  bindings`, `fast uniform bytes`, e os cinco juntos), os últimos 8 hashes distintos em ordem de uso, com o quadro do
  último uso de cada um; (2) a cada draw comparado, conta a posição em que o hash atual estava (1, até 2, até 4, até 8,
  fora) e, nos achados, a idade (mesmo quadro, quadro anterior, mais velho); move o hash para a frente; (3) uma linha
  nova no relatório, depois de `Draw coherence`, no mesmo grupo e nível dela, com as taxas por campo.
- **Fronteira:** o acumulador em `draw_path_stats.h` recebe hashes e índice de quadro como valores; o chamador Vulkan
  calcula/captura e o relatório externo imprime. Não recebe pipeline concreto, cache, logger ou política. Os cinco
  campos de 7.1 são aproximação estatística, não testemunhas completas de DP2.
- **Dono, thread e lifetime:** estado no pipeline, ao lado de `coherence_last`, escrito só pela trás e só com as
  estatísticas ligadas; alocado no primeiro draw medido do pipeline; morre com ele.
- **Não muda:** nenhum comportamento; o texto das linhas existentes; o custo com as estatísticas desligadas.
- **Testes:** casos do acumulador puro (posição e idade, despejo do nono hash, campos independentes) no harness que já
  hospeda `draw_path_stats.h`, com mutações; a contagem de linhas por nível do `back-stats-harness`.
- **Medidas e validação:** `msvc-check`; Windows: a linha nova nas partidas de 7 ("Rodada de DP0").
- **Pare se:** o estado por pipeline precisar ser lido por outra thread, ou o hash de um campo não estiver disponível no
  ponto em que `Draw coherence` é contada.

**Acréscimo de 2026-11-14 (depois de 7.3; mesma classe, só estatística):** a simulação ganha o recorte dos draws
**com tabela compacta** (o mesmo critério da linha `Texture spans by compact table`): para palavras de handle e ids de
view e sampler, os acertos 1/2/4/8 e a idade contados só nesses draws, com o número deles por segundo, como frase a
mais no fim da linha `Draw storage simulation (DP0)`. Os campos e os números que a linha já tem não mudam. Pare se o
critério de "tem tabela" não estiver disponível no ponto em que a simulação é anotada sem ler estado de outra thread.

### 7.2 Relato: recorte dos draws com tabela compacta na simulação (codador, 2026-11-14; sobre `d793af52`)

```text
Item: DP0 (simulação), acréscimo de 7.1. Commits: `d793af52..4ebd4a55` (1 de código; docs no seguinte). Relato: `draw-path-plan.md` 7.2.
Harnesses: frame-stats-harness 122 casos / 6.359 asserções, -O2, TSan e ASan (1 caso novo; o da linha ampliado); back-stats-harness 13 casos, 377 de 378 asserções, a falha que já existe na base ("PrepareCounter (occlusion segments): outside the level (basic)"), idêntico sem a mudança (377 de 378 em `origin/dev`); 40 linhas no completo.
Mutações: 10 novas de 10 derrubadas por asserção (`draw-path-mutants.sh`: 55 aplicadas no total, todas derrubadas; controle 0 de 23).
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `vk_graphics_pipeline.cpp` (o `msvc-check` o leu sem achados).
Só o Windows confirma: a primeira compilação MSVC do `vk_graphics_pipeline.cpp`; a frase nova nas partidas com `EDEN_BACK_THREAD_STATS=3`.
Custo esperado: nenhum com as estatísticas desligadas (dentro de `measure`); ligadas, 2 contas a mais por draw com tabela.
Lacunas locais decididas: o critério é `!compact_blocks.empty()` (o mesmo de `table_split.Note`), passado a `Simulation::Note` como parâmetro `has_table` sem valor padrão; o histórico por pipeline continua um só, alimentado por todos os draws; "primeiro uso" do recorte é o primeiro draw do pipeline que também tem tabela; as taxas são sobre os draws comparados com tabela.
Parei por: fim da entrega. Nenhuma condição de "Pare se" ocorreu (o critério está em escopo, só a trás).
```

Frase nova, no fim da linha `Draw storage simulation (DP0)` (a linha e a contagem por nível não mudam):
`... . Draws with a compact table: <n>/s, of which a pipeline's first use <n>/s. Of those compared, the hit rate of keeping 1/2/4/8 results per pipeline: handle words <n.n>%/<n.n>%/<n.n>%/<n.n>%, view and sampler ids <...>; age of the hits within 8, same frame/previous frame/older: handle words <n.n>%/<n.n>%/<n.n>%, view and sampler ids <...>`

### 7.3 Leitura da rodada de DP0 (planejador, 2026-11-14; `dev` `73a8ed95`; partidas `191657`, `191839`, `192120`, `192431` em `logs/2026-11-14-dp0-73a8ed9/`)

Grau: medido, uma partida por jogo, um relatório de 4 s de cada (o penúltimo), nível completo das estatísticas (os tempos por draw incluem os hashes da própria medida; o custo dela contra
"sem estatísticas" está em 7.4 e em `speed-round.md` V10.7). Não é medida de
velocidade. A sacada tinha ~3.170 draws por quadro contra 2.521 na partida `105948`: não comparo as duas.

| | Ocarina, sacada | FE, praça | Bananza, caverna |
| --- | --- | --- | --- |
| FPS; draws por quadro; µs por draw | 17,5; ~3.170; 8,57 | 18,4; ~3.660; 9,17 | 27,6; ~7.450; 3,48 |
| trás: preparar draw / outras escritas (% do tempo) | 47,6 / 23,8 | 61,8 / 15,4 | 71,5 / 11,8 |
| acerto guardando 1 / 8 por pipeline: palavras de handle | 75 / 85% | 78 / 86% | 97,5 / 98% |
| idem: ids de view e sampler | 78 / 94% | 78 / 86% | 98,5 / 99,9% |
| idem: bindings de storage | 87 / 97% | 81 / 83% | 91 / 91,5% |
| idem: bindings de uniforme | 6 / 22% | 23 / 31% | 35 / 38% |
| idem: bytes de uniforme copiados | 8 / 15% | 44 / 46% | 28 / 30% |
| idem: os cinco juntos | 5 / 10% | 16 / 17% | 26,5 / 28% |
| draws com tabela compacta: parcela; µs de handles + views + descritores | 27%; 8,5 | 9%; 26,9 | 0%; — |
| os mesmos três spans nos draws sem tabela (µs) | 0,81 | 0,51 | 0,49 |
| escritas de uma palavra no 3D, sem o que disparam: por s; ns cada | 2,55 M; 68 | 2,99 M; 37 | 3,36 M; 36 |
| corridas de escritas não executáveis: tamanho médio; parcela em corridas de 4 ou mais | 2,21; 16% | 2,20; 27% | 1,62; 17% |
| cópias de uniforme por draw; falhas do memo por endereço novo, por draw | 5,4 × 3,0 KB; 3,2 | 3,4 × 1,7 KB; 4,9 | 4,3 × 1,6 KB; 1,6 |
| lotes do `FlushCaching` com faixa em buffer registrado | 100% | 100% | 100% |

O que a rodada decide:

- **O draw inteiro guardado não paga** (os cinco juntos: 5 a 28%): os uniformes mudam quase sempre. Seções
  independentes (4.4) confirmadas como a forma. Guardar 8 em vez de 1 rende pouco fora das views do Ocarina; os
  acertos são do mesmo quadro em 80 a 97% (o último draw do mesmo pipeline basta como primeira tentativa).
- **DP2 encolhe para os draws com tabela compacta.** Neles está 80% (Ocarina) e 83% (FE) do tempo de texturas; os sem
  tabela já custam 0,5 a 0,8 µs e o Bananza não tem nenhum. Teto, se todo draw com tabela acertasse: ~7 ms por quadro
  no Ocarina (15,1 mil/s × 8,5 µs) e ~8,7 ms no FE (6,0 mil/s × 26,9 µs); nada no Bananza. **Falta um número:** a
  simulação não separa os draws com tabela; se as faltas (15 a 25%) se concentrarem neles, o acerto ali pode ser
  baixo. O portão de 7 (≥ ~50% em dois jogos) vale para esse recorte, ainda não medido.
- **DP5 vale menos que o estimado.** Corridas de ~2,2 escritas; teto de ordem de 2 a 3 ms por quadro no Ocarina
  (~1 M de escritas não executáveis por s, se cada uma poupasse ~45 ns), menos nos outros. Dois registradores pesam
  sozinhos no Ocarina: `0x6c3` (50 mil/s, 654 ns cada, sempre dispara trabalho: ~1,9 ms por quadro) e `0x556`
  (47 mil/s, 315 ns); pela numeração herdada seriam o report de query e o modo do render condicional (hipótese). Olhar esses dois handlers é mais barato que o bloco e vem antes dele.
- **DP4, cópia pulada por bytes iguais:** portão de 30% cumprido só no FE (44%) e no limite no Bananza (28%); no
  Ocarina 8%. A falha do memo é por endereço novo em todos (1,6 a 4,9 por draw): o caminho é o cache de tradução do
  endereço (6), não a comparação de bytes. Hipótese a conferir no código: se o tamanho copiado (1,6 a 3 KB por
  binding) é o que o shader usa ou o que o jogo liga.
- **DP6, filtro do `FlushCaching`:** a condição ("a maioria não toca buffer registrado") é falsa nos três: 100% dos
  lotes têm faixa em buffer registrado. O filtro negativo por página **não se aplica**; sai da lista.
- **Bananza** não ganha com DP2: o draw dele (3,48 µs, 7.450 por quadro) está em buffers (0,72 µs), uniformes
  (0,62 µs) e `post configure` (0,64 µs, que inclui os hashes da medida). Ganho ali vem de DP3 (buffers de vértice
  iguais em 60%) e de DP4.

Ordem que sai disto: (1) a simulação separada por draws com tabela, mais a leitura dos handlers `0x6c3` e `0x556`
(baratos, decidem DP2 e adiam DP5); (2) DP2 restrito à tabela compacta, se o recorte passar o portão; (3) tradução do
endereço dos uniformes (DP4); (4) DP3; DP5 só depois, se os dois handlers não explicarem as escritas.

**Recorte por tabela compacta (planejador, 2026-11-14; partidas `194357` Ocarina e `194539` FE em
`logs/2026-11-14-gpu-lists-cut-614ff48/`, `dev` `614ff486`; medido, uma partida, três relatórios iguais em ±1 ponto no
Ocarina).** As duas rodaram com `gpu_written_lists=cut` no padrão (o FE a 7 a 8 FPS por isso, `gpu-produced-data-plan.md`
15.22); a taxa é por draw e não deveria depender disso, mas no FE é hipótese até uma partida em `off`.

| Draws com tabela, acerto guardando 1 / 2 / 4 / 8 | Ocarina, sacada | FE, praça |
| --- | --- | --- |
| palavras de handle | 54 / 64 / 70 / 70% | 23–30 / 28–35 / 31–40 / 32–45% |
| ids de view e sampler | 58 / 72 / 81 / 84% | igual às palavras de handle |
| idade dos acertos | 94% do mesmo quadro (handles) | 100% do mesmo quadro |

- O portão de DP2 (≥ ~50% em dois jogos) **só passa no Ocarina**. Ganho estimado: ~4 a 5 ms por quadro no Ocarina
  (teto de ~7 ms × 54 a 70%), ~2 a 3,5 ms no FE (teto de ~8,7 ms × 25 a 40%), nada no Bananza.
- Guardar 4 por pipeline rende +16 pontos no Ocarina e +8 a 10 no FE sobre guardar 1: aqui N > 1 paga.
- No FE quase nada se repete entre quadros nesses draws, e a tabela tem ~1.010 elementos a ~35 ns cada: ali o custo é
  o tamanho da tabela, não a falta de memória do draw. Guardar o draw não é a resposta para o FE; a pergunta certa é
  por que o draw liga 1.010 elementos (quantos o shader usa), a conferir no código antes de qualquer desenho.
- **Decisão:** DP2 não vai a desenho fechado agora. Custa DP1 mais a separação dos efeitos (4.1) para ~4 ms num jogo.
  Antes dele: os handlers `0x6c3` e `0x556`, a tradução do endereço dos uniformes e o tamanho da tabela do FE.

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

## 8. Aproveitar a obra (`AGENTS.md` 4): o que já estava documentado para esta área

| Otimização documentada | Decisão | Motivo |
| --- | --- | --- |
| C0, descriptor set por banco (`future-optimizations-plan.md` 3) | fica para depois de DP2 | o payload guardado por draw cobre o mesmo custo no caminho push; o portão G1 sai de DP0 |
| C, heap bindless (`future-optimizations-plan.md` 4) | não entra | muda o shader gerado e pede os portões C-1 e C-2; reavaliar com o que sobrar depois de DP2 |
| E1, tamanho contíguo (`perf-ledger.md` 8.4) | feito (`speed-round.md` V8.4) | falta a rodada |
| E2, `FlushCaching` por draw | entra em DP6 | o contador que 8.4 pedia existe (V10.4, item 4) |
| E4, chave do pipeline; E6 e CQ6, fatos por pipeline; E7, LRU | entram em DP6 e DP2 | mesma área, commits próprios |
| E5, storage e texture buffers resolvidos em todo draw | é DP3 | — |
| CQ3, tabela de 1 elemento decodificada direto (`perf-ledger.md` 9.1) | absorvido por DP2 | o draw guardado pula a decodificação inteira no acerto |
| ids de view em vetor (Eglantine `863730d82`) | absorvido por DP2 | o acerto não consulta o mapa de ids |
| uniformes pequenos iguais (Eglantine `202c6b035`) | é DP4 | — |
| P-4, escritas de macro em bloco (`ocarina-walk-design.md` 5) | é DP5 | — |
| cache de tradução por thread (`gpu-contract-inventory.md` 7.9.37, P5) | decide-se em DP4 | só se a falta do memo for endereço novo |

## 9. O que não entra, e por quê

- **Rastrear escrita do jogo por proteção de página para as páginas de uniform e de handle:** custa nas threads do
  jogo, que já esperam as travas dos caches (`perf-ledger.md` 3), e a validação por conteúdo dispensa.
- **Memória do jogo ligada direto como buffer (sem cópia de uniform):** em Fast o jogo reaproveita a memória antes de a
  GPU ler (`gpu-produced-data-plan.md` 15.12); pede sinalização exata de conclusão primeiro.
- **Segurar as travas dos caches por vários draws; terceira thread; juntar a gravação do Vulkan:**
  `perf-ledger.md` 8.5 já decidiu, e nada aqui muda as premissas.
- **Trocar o backend:** o Vulkan worker está em 20% de um núcleo (`speed-round.md` V10.1). A fronteira neutra preserva
  a possibilidade de mudar API; não exige portar nem redesenhar todos os backends agora.
- **ECS, work-stealing, triple buffering e timestep fixo:** o texto de engines inspira localidade e fronteiras, mas
  esses mecanismos não têm gargalo/requisito demonstrado aqui. Donos de thread e a ordem do guest continuam os mesmos;
  snapshot é do uso observado, não licença para consumir o quadro anterior.
- **Frame graph e fallback visual genérico:** sem reordenar comandos do guest ou mascarar shader recusado com textura
  padrão. Falhas têm resultado/diagnóstico explícito; falha de memo usa o construtor atual. Hot reload não é objetivo.
- **Asserts como única defesa:** builds de produção também recusam referência inválida e contam o motivo; assertions
  e validation layers complementam os contratos, não são a garantia de correção.

## 10. Riscos e o que derrubaria

- **Efeito esquecido ou repetido** (risco maior): `verify` de payload não prova ordem. Exige inventário, casos de
  efeitos por acerto/falta/verify e integração real, reaproveitando `PrepareImageView` e `SynchronizeBuffer`.
- **Ponteiro obsoleto, reuso ou versão errada:** geração de slot, mapeamento e versão de bytes são fatos distintos.
  Identidade não retém recurso; versão não conclui GPU. Fechamento sem lifetime seguro ou proveniência é incompleto.
- **Acoplamento por tipos ou duplicação:** pacote com `Vk*`, núcleo lendo cache concreto, regra de validade no backend
  ou novo gerenciador paralelo viola 3.1; corrigir a fronteira antes de entregar a etapa.
- **Taxa de acerto baixa:** simulação responde recorrência antes de codar; acerto real inclui todas as testemunhas.
  Abaixo do portão não se constrói a seção; simulação não mede ganho nem certifica correção.
- **Custo residual:** política `off` mantém uma leitura por draw proposta; não aloca/captura/testemunha nesse caminho.
  `on` observa entradas e aplica efeitos em todo uso; custo de indireções, cópias e memória retida entra no A/B.
- **Derruba o plano:** simulação abaixo dos portões; divergência sem explicação por testemunha faltante; ganho da
  sacada abaixo do ruído após DP2; regressão de imagem ou custo acima do orçamento nos jogos que passam pelo caminho.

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
`IsRegionGpuModified` responde "algum bit na faixa"; buffers nascem alinhados a `CACHING_PAGESIZE` (64 KiB, ou 4 KiB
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

### 11.1 Medida antes do código: a espera da trava por núcleo (planejador, 2026-11-15; classe localizada, só estatística)

Linha nova, nível completo, depois de `Cache locks`: por núcleo emulado do jogo (e "outras threads" para quem não é
núcleo), aquisições por segundo e microssegundos de espera por segundo de `OnCPUWrite`, e o mesmo do balde `other`
(leituras, `GetFlushArea`). A linha `Cache locks` e os seus números não mudam. A sonda só roda quando a linha é
impressa (`BackStats::Probes`, `speed-round.md` V10.7). O núcleo chega a quem cronometra a trava sem mudar assinatura
de função do emulador fora das estatísticas. Pare se saber o núcleo exigir estado lido de outra thread.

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

