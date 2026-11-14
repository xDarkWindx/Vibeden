# Plano de arquitetura: um núcleo que não muda por jogo

Escrito em 2026-11-05 sobre `3c5c04a`. Documento para revisão crítica; as perguntas abertas estão na seção 9.
Graus de certeza como em `docs/gpu-produced-data-plan.md`: **verificado** (lido no código daqui),
**medido** (número de um commit ou doc, daqui ou dos forks), **hipótese**.

**Auditoria de implementação (2026-11-07, sobre `4e7a436`):** estado real, lacunas para Ocarina e critérios por
otimização em `docs/implementation-plan-audit.md`. As interfaces de transferência/dependência do protótipo ainda
não são APIs integradas dos caches. O roteiro permite itens locais em paralelo; não exige resolver todos os
problemas de coerência antes de um item de kernel, L4 mínima ou otimização que preserve ordem e efeitos.

**Revisão 1 (2026-11-05):** incorpora a revisão estática sobre `af61d42`, conferida no código. O que mudou
está na seção 10. As mudanças centrais: a tabela de páginas deixou de ser autoridade de coerência e virou
filtro; o modo "aprendido" não vale para comandos; nenhuma consulta a caches sai da thread de trás; e a
ordem de implementação põe diagnóstico e protocolo antes da arquitetura global.

**Revisão 3 (2026-11-05):** incorpora a terceira revisão, sobre `af41962`. O núcleo passa a ser descrito
por três contratos (memória, sincronização, apresentação; seção 2.2), com semântica de falha que preserva a
consistência (seção 12) e critérios de robustez e um protótipo pequeno como próximo passo (seção 13). O que
mudou está na seção 10.

## 0. Objetivo

Hoje, cada jogo novo pode exigir mudanças espalhadas pelo núcleo do emulador (coerência de memória,
sincronização, ligação de recursos), além do esperado (instruções de shader, macros, serviços).

**Meta (revisão 3):** incorporar uma descoberta sobre o hardware com **mudança localizada, efeitos conhecidos
e testes que protejam o resto**. Um jogo pode revelar uma regra de memória, sincronização ou apresentação
ainda desconhecida; isso é normal e vai acontecer. A descoberta vira uma regra geral do hardware, na camada
do contrato responsável (seção 2.2), com teste próprio, e corrige o comportamento para todos os jogos que
usam o mesmo mecanismo. Nunca uma exceção pelo nome do jogo.

**Critério prático:** "consigo adicionar esta regra, reproduzir o problema num teste pequeno e demonstrar
quais caminhos ela afeta?" Se a regra exige alterações dispersas ou depende de detalhes internos de vários
caches, falta uma abstração, ou a descoberta mostrou que o contrato estava incompleto (e o contrato é que
muda, explicitamente).

Três requisitos, nas palavras do usuário:

- **Maleável:** um comportamento novo entra como uma política ou um consumidor novo de uma estrutura que já
  existe, não como uma estrutura nova.
- **Idempotente:** as operações do núcleo são do tipo "garanta que X esteja em dia". Repetir uma delas tem
  o mesmo efeito que fazê-la uma vez. A consulta repetida custa pouco, mas não zero. Nenhuma correção depende
  de um evento ser entregue exatamente uma vez.
- **Rápida, mas segura antes de rápida (diretriz do usuário, 2026-11-05):** uma pequena regressão no FE é
  aceitável em troca de algo mais seguro, adaptável e agnóstico. O mais importante é antecipar e se proteger
  dos problemas antes que eles aconteçam, porque eles vão acontecer. O desempenho continua medido em todo
  passo, contra um **orçamento** explícito (seção 12.1), e não contra "zero regressão".

**Revisto pelo usuário em 2026-11-10 (`AGENTS.md` 1 e 4.1): velocidade e compatibilidade vencem arquitetura rígida.**
A meta e os três requisitos acima continuam como direção, não como condição de entrada: o projeto se mede por jogo que
abre, mostra a imagem certa e roda rápido. "Segura antes de rápida" deixa de valer quando o custo passa do orçamento num
jogo real ou quando a forma segura impede um jogo de rodar; nesses casos entra uma mitigação declarada, e o mecanismo
exato só volta à fila se a mitigação falhar num jogo ou custar demais.

## 1. De onde vem a troca constante (verificado neste fork e nos forks)

| Origem | Exemplos | Natureza |
| --- | --- | --- |
| Instruções e formas de shader | série `lower_to_maxwell` (8543dea, 89e0c53, 61eb9e1, 653d141...), geometry (0343eab), IABS (6e13f7d) | **Esperada.** É a camada que deve crescer. |
| Ponteiros que o recompilador não consegue mapear para buffers | d749943 (ponteiros carregados x slots NVN), atômicos de contadores de append do Bananza no Lichii | **Arquitetura.** A memória global escolhe, entre os buffers rastreados, o de base mais próxima abaixo do endereço (`spirv_emit_context.cpp:949-976`). Sem correspondência, loads podem dar zero e stores não escrevem; com rastreio errado, o acesso pode ir ao buffer errado. |
| Dados que a GPU produz e a CPU do emulador consome | 6d3dd9a e c2a5438 (macros), command lists (`docs/gpu-produced-data-plan.md`), downloads em fences (Lichii 15126fb) | **Arquitetura.** Cada consumidor tem sua regra; a precisão é uma chave global. |
| Ordem entre as threads | nove categorias de `Drain` (`DrainSite`, `back_thread_stats.h:248`, incluindo `DrainOther`; não são nove pontos de chamada); esperas por entrada nos forks (9479d8f) | **Arquitetura.** |
| Trabalho de GPU feito na CPU ou trocado por substituto | reset indireto do Bananza na CPU (98b6de5), substitutos de tensor e DLSS nos forks | **Arquitetura**, por falta de um lugar próprio. |
| Ligação de texturas por draw | bancos, tabelas compactas, memos (100adbf, 20d998e, 9c1e70d) | **Desempenho**, e frágil: cada jogo com outro padrão de banco pede outro atalho. |
| Variáveis de ambiente | 19 nomes distintos em chamadas `getenv("EDEN_...")` em `src/` (grep; não conta nomes montados em tempo de execução nem configurações da interface): `EDEN_BACK_THREAD_STATS`, `EDEN_CPU_WRITE_PAGES`, `EDEN_FLUSH_DRAWS`, `EDEN_GPU_HIGH_PARTS`, `EDEN_GPU_SPLIT`, `EDEN_HELD_WRITE_MERGE`, `EDEN_INLINE_DEFER`, `EDEN_MME_JIT`, `EDEN_NATIVE_ARITHMETIC_REPORT`, `EDEN_NATIVE_DESCRIPTOR_REPORT`, `EDEN_NATIVE_FRONTEND`, `EDEN_NATIVE_SHADER_FIXTURES`, `EDEN_NATIVE_SPIRV_CHECK`, `EDEN_NO_HEAP_REUSE`, `EDEN_NX2_MACRO_REFRESH`, `EDEN_NX2_RESETFIX`, `EDEN_NX2_VDEC_EOS_RELEASE_NOW`, `EDEN_TEXTURE_TABLE_STATS`, `EDEN_WINDOW_TITLE` | **Operação.** |

## 2. Princípios e contratos

### 2.1 Princípios

1. **Paga quem usa.** Cada mecanismo tem um teste barato que decide se o caminho caro roda. "Barato" é
   medido no FE; uma leitura atômica não é custo zero, ainda mais quando roda por página ou por draw.
2. **Versões ligadas a operações, não a páginas soltas.** Quem afirma "estes bytes estão em dia" é a
   operação que os transferiu (que faixas, de que versão, concluída quando), e não um campo de página.
3. **Uma fonte de verdade por fato, com dono.** Os caches são donos do conteúdo e das faixas exatas, e
   moram na thread de trás. Qualquer outra thread recebe resultados publicados por ela, nunca consulta os
   caches.
4. **Falha fechada e visível.** Instrução ou forma não suportada vira rejeição contada, com dump do
   programa, e nunca lixo silencioso nem crash.
5. **Políticas são dados.** Cada escolha de coerência ou de ordem é uma política registrada, com nome,
   padrão, override uniforme e contador.
6. **Sem especulação em comandos.** Dados lidos pela CPU do jogo podem usar políticas aprendidas;
   comandos (listas, parâmetros de macro, argumentos indiretos) só usam modos exatos, porque um comando
   errado muda estado que persiste.
7. **Código específico de jogo só como plugin**, reconhecido pela identidade do programa, fora do núcleo,
   desligável e com log.
8. **Verificável fora do jogo.** Toda mudança de núcleo deve poder ser checada no corpus de shaders e,
   depois, em replays de frames.
9. **Seguro por padrão, rápido por medição.** Entre dois modos corretos, o padrão é o mais barato. Entre um
   modo correto e um rápido que pode errar, o padrão é o correto, se couber no orçamento. Modos que podem
   errar só por escolha explícita.
10. **Mudança automática só para o lado seguro.** O emulador pode, sozinho, passar um consumidor para um modo
    mais exato quando detecta um problema; nunca o contrário dentro da sessão.
11. **Defender no ponto de consumo.** Todo dado que vem de um produtor que pode ter falhado ou atrasado
    (contagens de draw, argumentos indiretos, tamanhos, ponteiros) é conferido onde é usado, **antes** de o
    item mudar qualquer estado. Um valor impossível vira trabalho pulado e contado, não crash nem device lost.
12. **Falha preserva consistência.** Um item só é pulado se for possível provar que ele não mudou estado
    compartilhado (caches, registradores, comandos gravados). Se não for possível, o canal é suspenso com
    diagnóstico, ou o contexto é reconstruído. Continuar mesmo assim é opção explícita de compatibilidade,
    nunca o padrão.

### 2.2 Contratos

O núcleo é descrito por três contratos. Cada regra nova do hardware entra na camada responsável por um
deles, e os consumidores continuam usando a mesma interface, sem conhecer o jogo nem espalhar verificações
pelo rasterizador.

| Contrato | Pergunta que responde | Interface (proposta) | Dono |
| --- | --- | --- | --- |
| **Memória** | Quem produziu estes bytes, que versão o consumidor precisa e até quando ela vale? | `Request(faixas, posição do consumidor) → Transferência { bytes, produtores incluídos, versão, fence de conclusão, válida até }` | Thread de trás (caches) |
| **Sincronização** | Que condição precisa ser satisfeita, quem pode satisfazê-la e como esperar sem bloquear esse produtor? | `Dependência { condição (semáforo ≥/= valor, syncpoint ≥ valor, fence), quem satisfaz (canal, cliente do host1x, CPU), limite, ação ao estourar }` | Frente (agendamento dos canais) + quem satisfaz |
| **Apresentação** | Quando a imagem está pronta, quando pode ser exibida e quando seus recursos podem ser reutilizados? | `Frame { pronto (fence do produtor), exibível (ritmo e intervalo de troca), liberado (fence de liberação devolvida ao jogo) }` | Serviços de vídeo (vi2, decodificador) + thread de trás |

**Memória — "até quando vale":** uma transferência deixa de valer quando um produtor posterior escreve
nas mesmas faixas, quando a CPU do jogo as escreve ou quando o espaço da GPU é remapeado. O consumidor
recebe a validade junto com os bytes e não precisa saber por quê.

**Sincronização — "sem bloquear o produtor":** quem espera nunca segura um recurso de que o produtor
precisa. Um canal à espera fica estacionado, e a frente continua alimentando os outros canais (o produtor
pode estar num deles). Uma dependência que não se satisfaz no limite suspende o canal com diagnóstico
(seção 12).

**Apresentação — por que é contrato próprio (casos reais):** o Eglantine 6a22450 mostra o Bananza
rodando um frame à frente da thread da GPU e reescrevendo memória que ela ainda não tinha lido, com comandos
mal lidos, travamentos e crashes. A correção deles foi por título ("esperar cada frame do Bananza"), porque
a regra geral que testaram custava ao Mario Kart World (18 → 31 ms por frame). Neste fork, a liberação de
quadros do decodificador de vídeo já passou por correções do mesmo tipo (1207e2b, d03d95d). A regra geral
é: nada que o jogo enxerga como "liberado" (fence de apresentação, quadro do decodificador, conclusão
sinalizada antes da hora) pode deixar o jogo reaproveitar um recurso que o emulador ainda vai ler. O
snapshot de comandos daqui (`nvhost_gpu.cpp:392-397`) é uma aplicação parcial dessa regra (só para as
palavras das listas). Como este fork trata o "frame à frente" ainda não foi verificado.

**Toda extensão de um contrato declara:** a condição nova, as esperas novas, os recursos retidos (cópias,
buffers, canais estacionados), o custo quando ninguém usa, os caminhos afetados e o teste que reproduz o
problema. Regras de sincronização podem afetar o desempenho global mesmo com implementação localizada; a
declaração é o que torna esse custo visível antes de entrar.

### 2.3 Adaptação guiada pelo comportamento exigido (orientação do usuário, 2026-11-07)

O ponto de partida é **o que o guest precisa observar e por que precisa disso**. Implementações de outros forks
são evidências para descobrir o requisito e maneiras possíveis de atendê-lo. O desenho no Vibeden pode ser
inteiramente diferente, aproveitando os donos, estruturas e contratos locais.

Para cada descoberta, registrar uma cadeia curta:

1. **Consumidor e sintoma:** qual operação usa o resultado e onde aparece a primeira divergência.
2. **Requisito observável:** valor, largura, ordem, visibilidade, capacidade ou efeito que precisa ser preservado;
   separar esse requisito da API, estrutura de dados, constante ou organização escolhida pelo outro projeto.
3. **Evidência e grau:** comportamento observado em capture/execução; exigência documentada da ISA/ABI/API; ou
   hipótese inferida de um diff/relato externo. Ler um patch comprova o que ele faz, não por si só a necessidade
   do jogo ou a suficiência da solução. Uma hipótese declara como será confirmada ou derrubada.
4. **Solução local:** localizar o contrato responsável e escolher um mecanismo compatível com o código daqui,
   declarando limites e custos. Para desempenho: qual trabalho ou espera pode sair sem mudar o comportamento
   observável? O ganho externo não é requisito nem previsão de ganho local.
5. **Validação independente:** um caso que distingue comportamento correto e incorreto, seguido de integração,
   saúde/workload equivalentes e medição quando pertinente. O teste protege o requisito; formato de chamadas só
   é obrigatório quando a ordem/API faz parte da garantia que ele verifica.

Uma solução semelhante à externa é válida quando a ISA/ABI/API, o hardware ou a simplicidade a tornam adequada.
Não inventar uma alternativa ou abstração só para parecer diferente, nem exigir análise extensa de alternativas
sem uma escolha técnica relevante. Explicar a restrição ou vantagem e verificar o efeito é suficiente. Isso não
dispensa revisão, testes e as regras de não portar commits em bloco e de não selecionar correções pelo título.

## 3. Camadas

### 3.1 L0 — ISA (a que mais cresce por jogo)

- **Hoje:** decodificação Ampere → lowering para Maxwell → IR → SPIR-V. Rejeições contadas, com dumps
  (0b08912). `src/tests/video_core/native_shader.cpp` tem 292 declarações `TEST_CASE` (não é medida de
  cobertura da ISA, e elas não foram executadas para este plano).
- **Falta:** compilar um corpus de dumps inteiro fora do emulador e dizer o que regrediu. O Lichii tem
  `tools/shader-sweep` (ambientes serializados do cache de pipelines, sem Vulkan, `spirv-val` em cima).
- **Passo:** portar a ideia, com corpus por jogo fora do repositório. Roda na nuvem. Fluxo de um jogo novo:
  dump → sweep → implementar a instrução → fixture → sweep sem regressão.
- **Tensor (HMMA):** `VK_KHR_cooperative_matrix` como caminho rápido onde houver suporte. **Hipótese** de
  desempenho a medir.
- **Task/mesh (levantamento de 2026-11-07):** falta suportar a semântica correspondente nesta árvore; novos
  lowerings isolados não bastam. Um backend nativo exige extensão coordenada de estágios/IR, engine, descritores,
  chave/serialização do pipeline, capabilities e comandos Vulkan. Outra tradução é admissível se preservar os
  efeitos exigidos e tiver custo/limites verificados; `VK_EXT_mesh_shader` é uma estratégia, não requisito do
  guest. Escopo no estudo `ocarina-lichii-adaptation-study.md` G1. É capacidade geral, sem seleção por título,
  e não é dependência do item isolado de kernel `WaitIfEqual64`.

### 3.2 L1 — Memória: filtro de páginas + autoridade nos caches

- **Filtro:** um bitmap de 1 bit por 4 KiB do espaço de dispositivo (2 MiB), "esta página tem ou teve
  faixas escritas pela GPU entre os produtores já executados". Marcado pela thread de trás. Os
  consumidores usam o filtro para pular rápido o caso comum. **Bit desligado** só prova que nenhum produtor
  **já executado** escreveu ali; produtores na fila são tratados pela ordem (seção 3.3).
- **Autoridade:** continua nos caches, que guardam as faixas exatas (`gpu_modified_ranges`,
  `cpu_read_ranges`, Preflushable). Quem precisa dos bytes pede à thread de trás uma **transferência**:
  um objeto com as faixas, a posição do produtor no ring, a fence de conclusão na GPU e um buffer de destino.
  O consumidor só usa os bytes depois da conclusão e da publicação (release/acquire). Uma transferência
  parcial nunca marca a página inteira como em dia.
- **Custos que a revisão apontou:** marcar o filtro acontece onde a GPU escreve, o que inclui o caminho de
  draws (`MarkWrittenBuffer` com storage escrito). A marcação é uma leitura e, só se o bit estiver
  desligado, um `fetch_or` (como no Eglantine). Mesmo assim é custo por draw com escrita: medir no FE antes.
- **Ainda em aberto:** identidade do mapeamento (remapeamento do espaço da GPU invalida bits e
  transferências), escritas da CPU depois de uma transferência e páginas reaproveitadas (falsos positivos
  dos bits que nunca são limpos).
- **Primeiro consumidor:** command lists (`docs/gpu-produced-data-plan.md`, 4.2).

### 3.3 L2 — Ordem

- **Hoje:** o ring do split já é uma linha do tempo (posição escrita pela frente, `consumed` pela de trás).
  Cada local que precisa de algo da de trás chama `Drain` e espera a fila inteira.
- **Proposta:** marcos anotados na frente ao enviar (último produtor de compute ou cópia, última espera de
  host) e um primitivo `WaitFor(posição)` que espera a de trás passar de um marco.
- **Posição não é dependência (revisão 2):** a thread de trás ter processado um método de espera não quer
  dizer que a condição dele foi satisfeita. Hoje o acquire de syncpoint nem espera (`puller.cpp:126-132`), e
  um produtor de outro canal pode nem estar no ring ainda. Um marco de espera de host carrega a condição
  (semáforo e valor, syncpoint e valor) e só vale quando ela é satisfeita; passar da posição serve para
  ordem, não para conclusão. Conclusão na GPU é outra coisa ainda (fence).
- **Regra de dono (revisão):** depois de um `WaitFor`, a thread de trás **continua** executando. Por isso a
  frente não pode consultar `IsMemoryDirty`, fazer `FlushRegion` nem tocar no scheduler. Hoje essas consultas
  passam pelo rasterizador e pelos locks dos caches (`memory_manager.cpp:518`, `vk_rasterizer.cpp:862-878`).
  O padrão é: a frente envia uma chamada para a de trás (`Defer` com resultado), a de trás executa na
  posição certa e publica o resultado, e a frente espera só por ele. Isso vale também para o tempo de vida
  das cópias.
- **Cuidado (medido aqui, 3.14 do plano do split):** cada espera que esvazia o ring deixa a thread de trás
  ociosa até a frente voltar. Trocar `Drain` é feito local a local, cada um com A/B no FE.
- **O que não muda:** o dono do scheduler e a ordem dos chunks.

### 3.4 L3 — Recursos

**Memória global:**

- **Hoje (verificado):** escolha do buffer rastreado de base mais próxima abaixo do endereço
  (`spirv_emit_context.cpp:976`); sem correspondência, loads podem dar zero e stores não escrevem. Atômicos
  globais de 64 bits lançam exceção nos emissores citados (`emit_spirv_atomic.cpp:473-485`).
- **BDA (`VK_KHR_buffer_device_address`) é um projeto, não um fallback isolado (revisão):** exige residência
  de toda página que o shader pode tocar, endereços que continuam válidos quando o buffer cache substitui
  buffers, aliasing e atomicidade corretos entre acessos rastreados e por ponteiro, limites e remapeamentos,
  e coerência (o emulador não sabe o que o shader escreveu por ponteiro). Fica como estudo separado.
- **Alternativa menor para os atômicos de append:** ampliar a identificação e o binding dos buffers de
  contador (o `CollectAtomicPointers` do Lichii), sustentada pelos shaders capturados.

**Texturas:** heap bindless persistente com slots versionados (TIC escrito, imagem criada, apagada,
reescalada ou escrita pela CPU sobem a versão). É o maior ganho possível no FE, e o mais arriscado. Antes
dele, é preciso resolver aliases, preparação das imagens e versões dos descritores. O degrau de entrada são
os arrays de ids (Eglantine #256), só com ganho medido.

### 3.5 L4 — Políticas

Uma tabela única (`video_core/policy.h`), lida uma vez no início, com sintaxe uniforme
(`EDEN_POLICY=nome=modo,...`). As variáveis atuais viram aliases durante uma transição.

| Política | Modos | Padrão |
| --- | --- | --- |
| `list_fetch` | `submitted` / `exact-drain` / `after-dependency` (experimental) | `submitted` até a validação (gpu-produced-data-plan 4.2) |
| `macro_params` | `submitted` / `exact` | como hoje |
| `cpu_buffer_read` | `none` / `learned` / `fence` | `learned` (concessão de precisão que já existe no Vulkan; seção 12.3) |
| `cpu_texture_read` | `none` / `exact` | `none` (hoje) |
| `semaphore_order` | `immediate` / `ordered` | `immediate` |
| `invalidate_flush` | `off` / `on` | `off` |
| `split` | `0` / `1` / `2` | `2` |

- **"Learned"** nunca para comandos (princípio 6). Para dados lidos pela CPU do jogo ele é uma concessão de
  precisão, não uma política segura (seção 12.3).
- **Accurate não é "todas as políticas no máximo" (revisão).** O nível High hoje controla, além das quatro
  partes de `accuracy_parts.h`: queries precisas (`vk_query_cache.cpp:177`), renderização condicional
  (`:1520-1540`), o split desligado (`gpu_split.cpp:77-80`), o adiamento de fences (`fence_manager.h:82`,
  `:113`) e o DMA Safe por padrão (`dma_pusher.cpp:142-143`). Primeiro mapear todos os efeitos; depois
  definir um preset `accurate` que os reproduza, e só então aposentar `EDEN_GPU_HIGH_PARTS`.
- Durante a migração, nenhuma política muda de padrão: o passo é só reorganizar e medir.
- Cada política tem contador no `EDEN_BACK_THREAD_STATS`.

### 3.6 L5 — Plugins por identidade

- Interface única: `match(program_hash, contexto) → handler`. Custo: uma busca de hash por programa novo,
  não por draw. Cada plugin com chave para desligar, log na primeira ação e teste com o programa capturado.
- Primeiro: o reset indireto do Bananza (98b6de5), sem mudar de comportamento.

### 3.7 L6 — Verificação e observabilidade

- **Corpus de shaders** (seção 3.1).
- **Replay de frames (longo prazo, revisão):** GPFIFO mais a memória lida não basta quando o conteúdo atual
  existe só em recursos da GPU. Precisa capturar estado inicial coerente, mapeamentos, estado das engines,
  sincronizações e os dados produzidos dentro do frame. Lavapipe serve para validação funcional parcial,
  não para desempenho nem para igualdade numérica com a NVIDIA. A comparação é por pixel, com métrica
  definida (por exemplo, erro máximo por canal e fração de pixels acima do limite).
- **Depuração ao vivo:** o servidor opt-in com MCP do Lichii (#111), quando o fluxo pedir.

## 4. Como fica a vida com um jogo novo

1. Rodar, juntar o log e os dumps.
2. Rejeições de shader → L0: implementar, fixture, sweep.
3. Imagem errada sem rejeição → diagnóstico do consumidor suspeito (o build de diagnóstico de listas é o
   modelo), e depois políticas em modo exato, uma por vez, com o resto constante. **Sem rejeição de shader
   não quer dizer shader correto** (revisão 4): uma tradução aceita pode dar resultado errado.
4. Se nenhuma política consertar, **pode ser** que o jogo tenha revelado uma regra do hardware que os contratos ainda
   não cobrem. Pode ser também implementação errada de uma regra conhecida, recurso errado, estado persistente,
   shader, apresentação ou configuração (revisão 4). Antes de decidir, o roteiro do agente localiza a primeira
   divergência (seção 4.1). Se for regra nova:
   ela entra como regra nova no contrato responsável (seção 2.2), com teste que reproduz o problema e a
   declaração de esperas, recursos retidos e custo sem uso. Se a regra não couber em nenhum contrato sem
   mudanças espalhadas, o contrato é que muda, explicitamente.
5. Algo que só o jogo faz e que não vale emular → plugin.

### 4.1 Roteiro do agente (revisão 4; o roteiro detalhado é um doc próprio, a escrever)

O roteiro localiza a **primeira divergência**; não sai experimentando precisão.
1. **Reprodução identificável:** build, driver, configurações **efetivas** (a resolução da L4), save ou cena, a imagem
   esperada e o momento do defeito.
2. **Localização:** o efeito não foi desenhado, foi desenhado errado, ou sumiu numa etapa posterior?
3. **Inspeção:** draw ou dispatch, shader, recursos ligados, formatos, dimensões, conteúdo antes e depois, queries e
   condição de execução.
4. **Experimento controlado:** mudar **uma** política suportada, ou desligar um passe, registrando também a interferência
   da ferramenta. Às vezes é preciso testar pares, porque as peças interagem.
5. **Caso mínimo:** só então decidir entre bug de implementação, contrato incompleto ou substituto específico (L5).

Cada sintoma tem o seu ponto de partida. Imagem borrada começa pela resolução dos alvos, mip/LOD, sampler e passes
temporais. Objeto ausente começa pelo draw ou dispatch, pelos argumentos, pelo shader e pela oclusão. Nenhum dos dois
começa pela coerência de command lists. A captura de frame (Vulkan, RenderDoc quando funcionar) tem valor imediato e o
replay completo pode esperar; a captura localiza o passe, mas não prova que a ordem emulada estava certa. O servidor
MCP do Lichii (#111) é um adaptador de operações de inspeção: o trabalho do renderer vai para a thread dona, com limites
e resposta explícita quando não puder executar, nunca por outro caminho de acesso aos caches.

## 5. Ordem de implementação

### 5.0 Ordem vigente (consolidada em 2026-11-09)

**Desempenho:** a ordem detalhada fica em `perf-ledger.md`, "Mapa de desempenho" (2026-11-12); esta seção dá a ordem geral do projeto.

Uma lista só, juntando a tabela original desta seção, o rumo de 5.1, a ordem de 5.2.2 e as duas decisões do usuário de
2026-11-09. Onde esta lista e as subseções divergirem, vale esta; as subseções continuam sendo a fonte das condições e das
evidências de cada passo. Estados: `handoff-template.md` 2. O que falta rodar no Windows: `handoff-planner.md` 3.

| # | Passo | Estado | Condições e detalhe |
| --- | --- | --- | --- |
| 1 | Endurecimento da memória segurada: D1, T4.0, T4.1, grão de 4 B (O1), T4.2, T4.3 | `encerrado`; o 4 B é mitigação, não garantia exata | 5.1; `t4-coherence-fix-plan.md` |
| 2 | L4 mínima: registro de políticas, onda 1 | `encerrado` (marco em `l4-policy-design.md` 5.20). Onda 2 (chaves que ainda são `getenv` direto): `aberto`. Roteiro do agente (4.1): só a versão curta, `AGENTS.md` 8 | 5.1 |
| 3 | Defeitos que não esperam a arquitetura: 7.7 (downloads não coerentes), observação de A2 e do dono do `Composite` (7.8, passo 1), 7.5 (oclusão) | 7.7 `encerrado`; diagnóstico do 7.8 `encerrado`, mudança do dono `aberto`; 7.5 `aprovado` | 5.1 (tabela de defeitos), 5.2 A1 e A2; `gpu-contract-inventory.md` 7.0 |
| 4 | A3 + A4 numa fatia: command list em diagnóstico num consumidor real (protótipo 13.2) | `aprovado` | 5.2.1 item 2, 5.2.2 item 3; `gpu-produced-data-plan.md` 13 |
| 5 | **Jogos que param hoje**, um subsistema por jogo, cada correção como regra geral com teste: Mario Tennis e Kirby (V1), StarFox (C1), Ocarina (O5), Kirby (`nvmap`), VIC e apresentação (VIC-B1 a VIC-B8) | V1 e C1 `aprovado`; O5 `aberto`, é o trabalho em curso; `nvmap` e VIC `aberto` | decisão do usuário, 5.2.2; `game-notes.md`, `ocarina-plan.md`, `video-plan.md` |
| 6 | B7: perfil de frente, trás, worker e threads do jogo, nos três jogos | FE feito (`back-thread-split-plan.md` 3.23); Bananza e Pokopia `aberto` | 5.2 B7 |
| 7 | **Primeira fatia da pipeline nova:** pacote de draw na mesma thread, preservando submissões | `aberto`; começa depois do passo 5 | 5.2.2 item 4; `future-optimizations-plan.md` 2 |
| 8 | Concorrência e substituição do legado, por consumidor | `aberto`; só depois de ownership, progresso, lifetime e falha cobertos nos caminhos migrados | 5.2.2 item 5 |
| 9 | L5 mínima: migrar o reset indireto do Bananza sem mudar o comportamento | `aberto`; independente, pode entrar antes se for pequena | 5.1 item 4 |
| 10 | Ensaios de compilação (B1: LTO, AVX2, PGO, clang-cl) | `parado` até o fim do projeto, depois da pipeline nova | decisão do usuário, 5.2.2 |
| — | Opcionais, só com medição que justifique: A5 (filtro de páginas), B2 (afinidade), B3 e B4 (chave, ids, slots), B5 (HLE de macro), B6 (agrupar métodos), A6 (captura) | `aberto` | 5.2 (tabelas A e B), 5.2.1 |

O que derrubaria esta ordem: o perfil (passo 6) mostrar o limite fora da thread de trás; um jogo do passo 5 revelar uma regra
que a fatia do passo 7 precisa generalizar de outro jeito.

### 5.0.1 Tabela original (2026-11-05), superada por 5.0

Fica como registro do raciocínio inicial. Cada passo entrava sozinho, com A/B no FE (praça e palácio, draws/s com estatísticas
desligadas) e sem mudar o padrão antes de medir.

| # | Passo | Risco para o FE |
| --- | --- | --- |
| 1 | Corpus de shaders + sweep; inventário de configurações e de todos os efeitos do nível High | nenhum |
| 2 | Diagnóstico de command lists e matriz de testes (gpu-produced-data-plan 4.1), sem trocar a fonte | nenhum com o diagnóstico desligado |
| 3 | Teste das faixas de downloads pendentes (15126fb), independente do Bananza | baixo |
| 4 | Casos dirigidos num harness (primeira escrita, outro canal, retomada, reuso pela CPU, dois produtores); espera real do acquire de syncpoint, atrás de chave | médio na espera de syncpoint; A/B |
| 4b | Protocolo mínimo: filtro, dependências satisfeitas (não só posições), cópias ordenadas na posição do consumidor e publicadas pela thread de trás, conclusão na GPU | médio; medir o custo fixo e das esperas |
| 5 | Consumidor de command lists, opt-in; validar reutilização pela CPU, primeira escrita e retomada depois de acquire | baixo enquanto opt-in |
| 6 | Decidir: reverter o 6d3dd9a no split, padrão do consumidor | o objetivo é ganhar de volta as macros na frente |
| 7 | Registro de políticas (sem mudar padrões) | nenhum |
| 1b | Proteções da seção 12.2 que não dependem de nada: guardas no consumo, contenção de exceções, esperas com limite, relatório de saúde | baixo; entram cedo, junto do passo 1 |
| 8 | Trabalhos separados, cada um com evidência própria: arrays de ids, plugins, BDA, heap bindless, replay | varia |

### 5.1 Rumo revisado (2026-11-06, usuário e revisão 4)

O próximo marco entrega **capacidade de extensão e de investigação**, sem esperar que todos os defeitos conhecidos
estejam resolvidos. O endurecimento do núcleo (T3, D1, T4.0, T4.1 e O1) foi útil; continuar só nele deixaria o objetivo
da seção 0 sempre para depois.

**O marco:** um agente consegue reproduzir o defeito, consultar as políticas efetivas, fazer uma investigação curta e
localizar a mudança num contrato ou num handler, sem precisar conhecer todos os caches.

**Estado:** em 5.0 (os passos 1 e 2 desta lista estão encerrados; o 3 é o A3/A4; o 4 não começou). O roteiro do agente
(4.1) ainda não é doc próprio: o `AGENTS.md` 8 traz a versão curta.

**Ordem:**
1. Concluir o O1 experimental (`held_write_grain`), sem fazer dele requisito para declarar a memória correta.
2. **L4 mínima**, mais o roteiro do agente e um resumo das configurações efetivas. As escolhas existentes são migradas
   preservando o comportamento e os padrões. **Aceite:**
   - reproduz o preset atual;
   - mostra os valores efetivos;
   - permite mudar uma escolha suportada sem editar código;
   - é consumida pelos caminhos reais: uma tabela que só documenta os `getenv` não entrega a bissecção.
3. **Protótipo 13.2 integrado a um consumidor real**, primeiro em diagnóstico. Outro modelo isolado no harness não basta.
4. **L5 mínima**, migrando o reset indireto do Bananza (98b6de5) sem mudar de comportamento. Pode vir antes do 3 se for
   pequena e bem delimitada; o sistema completo de plugins não é dependência do contrato de memória.

**L4 mínima, desenho (revisão 4):**
- **Registro:** nome estável, modos **implementados** (nada de anunciar modo que não existe: `exact-drain` não aparece
  como garantia só porque o nome está na tabela), padrão, classificação (compatibilidade, experimental ou garantia
  validada) e restrições entre modos.
- **Resolução:** preset, configuração, apelidos e overrides, com precedência explícita e o resultado registrado.
- **Uso:** campos tipados, resolvidos fora do caminho quente; nada de busca por string nem mapa por draw.
- **Validação:** opção desconhecida ou combinação não suportada dá erro claro; nunca é ignorada nem executada pela
  metade.
- **Observação:** a configuração efetiva sempre identificável. Contadores de execução só quando necessários e ligados;
  saber qual modo está ativo é diferente de contar cada uso.
- **Accurate:** separar com cuidado, porque as peças interagem. Manter um preset equivalente ao comportamento atual e
  liberar só combinações com contrato conhecido.
- **Fronteiras:** ler tudo uma vez na partida só preserva o comportamento se a escolha já é fixa hoje. Onde há mudança
  numa fronteira de execução, preservar a fronteira ou declarar que o override exige reinício.

**Defeitos que não esperam a arquitetura inteira:**

| Problema | Prioridade |
| --- | --- |
| 7.7, memória não coerente nos downloads | correção localizada **cedo**, antes de confiar nos downloads como referência de diagnóstico |
| A e M | não bloqueiam a L4; bloqueiam chamar uma transferência de "exata" quando ela atravessa essas janelas. Tratados na integração do contrato de memória, com escopo explícito |
| 7.5, queries de oclusão | item próprio e próximo; tem prioridade quando a investigação envolve objeto ausente, renderização condicional ou ferramenta que muda submissões |
| W1 | mantém-se a precondição: handlers e ferramentas novos não podem pôr outro escritor no mesmo gerenciador |
| G residual | continua declarado; o O1 não dá garantia exata a quem precisa dela |

Uma política **seleciona** um comportamento; não substitui o conserto do mecanismo que promete executá-lo. E nem todo
conserto precisa passar antes pelas interfaces novas: uma correção pequena e comprovada no cache pode entrar direto, com
o contrato e o teste correspondentes.

**O1 como política:** `held_write_grain`, com os modos `legacy-64` e `grain-4` (padrão desde `bb19cfd`; o nome
`experimental-4` desta revisão não foi o implementado e hoje é rejeitado), nenhum chamado de "exato". A interface é
`EDEN_POLICY=held_write_grain=...`, e `EDEN_DIRTY_GRAIN` fica como apelido temporário, com precedência definida
(`env-switches.md`, `l4-policy-design.md` 5.14). No O2, o consumidor pede "preservar as escritas exatas"; o grão e a representação são decisões
internas.

### 5.2 Rumo depois da L4 — revisão sobre `12a4de5` (2026-11-07)

**Decisão do usuário (2026-11-07):** rumo aceito como revisado em 5.2.1–5.2.2. A ordem vigente está em 5.2.2; os
desenhos de contrato (A2 suspensão, 7.5, A3/A4, B5, B6) continuam a fazer. O planejador conferiu no código as
premissas corrigidas pelo revisor: `OnCPUWrite` chama `WriteMemory` no caso não segurado
(`buffer_cache.h:186-189`) e a trava de texturas mais a invalidação do pipeline depois (`vk_rasterizer.cpp:1004-1010`);
`Defer` ordena uma função sem resultado (`gpu_split.h:93-104`); o reset de oclusão segue em `vk_scheduler.cpp:469`;
o exemplo de perfil força `-DENABLE_LTO=OFF` (`vibeden.local.example.psd1:29`). Reforço medido no eden-fefw: na rodada
9, `OnCPUWrite` teve 0 casos não registrados/s (`back-thread-split-plan.md` 3.13), então um filtro negativo de páginas
quase nada pularia no FE. O que derrubaria a ordem: o perfil novo (B7) mostrar o limite fora da trás, ou um ensaio B1/B2
com ganho que mude a meta.

Contexto: o FE é limitado pela CPU, na thread de trás (10,85 µs por draw, ~83% ocupada, 20,5 FPS; para 30 FPS, −28% de
trabalho por quadro; `back-thread-split-plan.md`, resumo). O usuário propõe reescrever a pipeline que gargala,
desacoplada do código legado depois de testada (handoff do planejador da época, hoje em `history/planner-2026-11.md`). **Parecer: direção aceita com os ajustes
abaixo; ainda não é desenho aprovado para implementar a reescrita.** A meta de desempenho é uma estimativa dos
docs, não uma previsão de ganho. Graus: leitura local conferida nesta revisão; números antigos atribuídos aos
docs e aos autores; ganhos novos são **hipóteses**. Não houve execução de jogo nem releitura dos patches externos.

**A. Base e dependências locais da reescrita**

Não é preciso concluir toda a lista para começar. A primeira fatia é um pacote consumido **na mesma thread**,
preservando ordem e fronteiras; a lista indica o que cada mudança posterior exige. A5 é otimização opcional e o
servidor completo de A6 não é pré-requisito. A L5 mínima da 5.1 continua independente.

| # | Item | Por que serve a qualquer mudança futura | Classe provável |
| --- | --- | --- | --- |
| A1 | Separar 7.7 (invalidação de downloads) de 7.5 (oclusão preservada entre submissões) | 7.7 cedo, antes de usar esses downloads como referência; 7.5 antes de variar submissões ou confiar numa captura que as varie. A primeira fatia pode preservar as fronteiras atuais | 7.7 localizada se só cumprir o contrato existente; 7.5 contrato |
| A2 | Separar observação de trabalho útil da nova semântica de falha | tentado/enviado/adiado/rejeitado e saúde antes de aceitar ganho; suspensão persistente é mudança de comportamento própria, incluindo consumidores e sinais de conclusão | instrumentação localizada se não alterar execução; suspensão é contrato |
| A3 | Execução no dono, ordenada na posição do consumidor, com resultado e término explícitos | adaptar o caminho existente para o primeiro consumidor de A4; inventariar também callbacks de `Composite`, modo sem split e encerramento. Não criar um executor genérico antes desse uso | contrato |
| A4 | Tipos de identidade, versão, dependência, conclusão e validade, apenas os usados pelo consumidor real de 13.2 | começar com command list em diagnóstico; o pacote de draw exige depois registradores e memória por posição. Não criar de uma vez os tipos futuros de C0/bindless | contrato |
| A5 | Filtro conservador de páginas, como experimento independente de desempenho | pode evitar consultas negativas; não substitui o rastreio nem retira por si só o lock de `OnCPUWrite`. Medir candidatos, acertos negativos e custo de manter/publicar o filtro | contrato; opcional antes da reescrita |
| A6 | Medição, captura mínima e só depois transporte de depuração, por partes | perfil pode começar com ferramentas existentes; a captura fornece evidência diferencial, com limites de validade. Não exigir o servidor completo para medir nem tratar o legado como prova de correção | leitura de status pode ser localizada; readback, sincronização e lifetime são contrato |

Fora, por ora: L5 completa, BDA, replay, verificador por amostragem e estruturas para bindless antes dos portões.

**B. Ideias contra o limite de CPU**

| # | Ideia | Evidência ou motivo | Custo e risco |
| --- | --- | --- | --- |
| B1 | Ensaios separados: LTO primeiro; depois AVX2, PGO e clang-cl, se justificados | `ENABLE_LTO` é OFF por padrão e no perfil de exemplo (`UseLTO.cmake:9`, `vibeden.local.example.psd1:29`). O build efetivo do usuário exige cache e comandos reais; ganho é hipótese | localizada por ensaio; compilação global pode expor UB e diferenças numéricas/ABI. PGO exige instrumentar, treinar e recompilar; clang-cl exige validar a toolchain |
| B2 | Afinidade por thread/topologia, separada de desligar SMT | a disputa de núcleo físico é hipótese; ~83% ocupada não prova disputa com o irmão SMT | experimento localizado e opt-in; identificar núcleos/irmãos reais, migrações, clocks e afinidades efetivas; fixar só a trás não reserva o irmão |
| B3 | Medir cálculo repetido da chave/estado; eliminar duplicação local antes de mover trabalho para a escrita | o código já usa sujeira em partes da chave e dos estados dinâmicos; chamar por draw não prova recalcular tudo. Ganho externo de #412 não mede a proposta inteira | localizada se preservar efeitos; nova propriedade/consumo de sujeira é contrato, com invalidação por canal, pipeline e command buffer |
| B4 | Vetores de ids e iteração de slots como itens separados; filtro por página sob A5 | números antigos do VS e das rodadas 3.13/3.19 orientam novo perfil; não são ganho atual nem somáveis | localizadas se preservarem identidade, ordem e invalidação; consulta conservadora não substitui resposta exata de `IsRegionGpuModified` |
| B5 | Perfilar macros nativas e avaliar HLE por identidade completa do programa | ~3,6 milhões de escritas/s é volume antigo; os 80% do ring **incluem draws executados dentro dos métodos**, não são custo exclusivo do JIT/MME | contrato; equivalência de efeitos e entradas, fallback antes de efeitos e teste diferencial; não depende da reescrita inteira |
| B6 | Primeiro agrupar uma sequência ordenada de métodos; avaliar compactação de estado separadamente | reduzir entradas pode ajudar, mas métodos têm efeitos, draws adiados e leitores intermediários | contrato; preservar barreiras, leituras, canal, publicação e progresso; A3 sozinha não satisfaz esses requisitos |
| B7 | Perfilar frente, trás, worker e threads do jogo, nos três jogos | medir onde está o limite atual; ferramenta existente serve, sem esperar o `sample` de A6 | medição; triagem no FE e confirmação nos demais antes de mudar padrão |

#### 5.2.1 Evidências e condições que faltavam

Referências abaixo relativas a `src/`, conferidas em `12a4de5`.

1. **A5 não conserta sozinho a disputa.** `RasterizerVulkan::OnCPUWrite` toma a trava do buffer, pode tomar a de
   textura e invalida pipeline (`renderer_vulkan/vk_rasterizer.cpp:994-1011`). `BufferCache::OnCPUWrite` consulta
   registro/sujeira **e chama `WriteMemory`** (`buffer_cache/buffer_cache.h:170-190`). Os 111–124 mil casos held/s
   das rodadas antigas (`back-thread-split-plan.md` 3.13) eram majoritariamente positivos; um filtro negativo pode
   ajudar pouco. O bitmap exige publicação sem janela de falso negativo entre consultar, gravar e consumir,
   identidade de mapeamento, cobertura dos produtores e protocolo para limpar bits. W1/P0 continuam valendo.
   `IsRegionGpuModified` consulta faixas exatas (`buffer_cache.h:759-774`): página positiva exige o caminho exato;
   aproximar o retorno por página pode mudar uploads/downloads. Testar escrita concorrente, remap, página parcial
   e cruzamento de páginas antes de retirar qualquer lock.
2. **A3 e A4 precisam nascer juntos num caso real.** `GpuSplit` é SPSC (`gpu_split.h:27-32`); `Defer` ordena uma
   função, sem retorno ou protocolo geral de cancelamento (`:93-104`). Não enviar diretamente ao ring de uma
   segunda thread. `Drain` espera consumo na CPU (`gpu_split.cpp:244-256`), não conclusão Vulkan/publicação de bytes.
   Definir quem pode pedir, ordem por canal/consumidor, publicação do resultado, fila cheia, falha, cancelamento,
   stop/restart e lifetime. Não esperar segurando recurso exigido pelo produtor. Incluir progresso sem novas
   entradas do guest (auditoria A3), além de teste de resultado; timeout não satisfaz dependência.
3. **Ownership não se resolve com uma função de encaminhamento.** `GPU::RequestComposite` registra callbacks que
   chamam `renderer->Composite` (`gpu.cpp:398-419`); o `SyncpointManager` executa ações no chamador de registro ou
   incremento, inclusive sob seu guard (`host1x/syncpoint_manager.cpp:10-33,73-90`). `Composite` usa scheduler
   (`renderer_vulkan/renderer_vulkan.cpp:242-265`). Conferir caminhos de callback, fences e destruição antes de mudar
   o dono; nunca esperar pelo dono sob o guard. O caminho existe; uma corrida concreta continua hipótese. As
   referências antigas ao decodificador são pistas históricas, não prova de que ele chama `Composite` diretamente.
4. **A2 contém duas entregas.** A contagem de draws antecede pipeline/retornos (`vk_rasterizer.cpp:335-395`), e a
   falha é apagada (`dma_pusher.cpp:60-79`, `gpu_split.cpp:336-352`). Primeiro tornar resultados observáveis sem
   mudar execução, distinguindo adiamento de rejeição e sem contar duas vezes uma tentativa retomada. Suspensão
   persistente pede desenho do canal e seus dependentes, sinais/fences, teardown e modo sem split; não basta reter
   a flag. Não mudar o padrão no lote de métricas. Testar produtor rejeitado → consumidor → conclusão e produtor
   independente capaz de avançar. Contadores de desempenho ficam atrás da chave; falhas mantêm diagnóstico explícito.
5. **A6 não fornece um oráculo absoluto.** O legado contém defeitos conhecidos. Comparar estado/recursos e resultados
   guest na mesma posição, com casos independentes do contrato; igualdade entre duas execuções erradas não basta.
   Não executar dois caminhos com efeitos no mesmo guest. Readback precisa de conclusão, invalidação, lifetime e
   estado inicial coerente; declarar passes omitidos, custo, submits e alterações em queries. 7.5 segue presente em
   `vk_scheduler.cpp:469-471`; 7.7 segue nos downloads de produção (`buffer_cache.h:714-746,2296-2312`), embora o
   `blkcmp` já invalide (`:2244`). O servidor externo só foi descrito nos docs: seu diff ainda precisa de revisão.
   Status/profiler podem vir cedo; captura que muda sincronização é contrato e só vale nos caminhos validados.
6. **B3/B5 precisam de perfil exclusivo.** `FixedPipelineState::Refresh` já consulta sujeira
   (`renderer_vulkan/fixed_pipeline_state.cpp:190,230,249`); viewport também (`vk_rasterizer.cpp:1540`). Estado Vulkan
   é invalidado ao trocar contexto (`vk_scheduler.cpp:461-466`), sem escrita guest. Derivar na escrita não elimina
   essa obrigação e pode recalcular várias vezes antes de um draw. Para B5, separar interpretação/JIT, emissão no
   ring e execução dos métodos: os 80% antigos incluem rasterização (`back-thread-split-plan.md` 3.19).
7. **B5 é compatível com a regra contra hacks por jogo, com condições.** Identificar programa completo (ISA,
   ponto de entrada, código e geração; hash como índice com verificação de identidade), sem nome/ID do título.
   Declarar entradas e efeitos: parâmetros consumidos, registradores, memória, ordem de métodos, falhas e estado
   persistente da MME. A implementação nativa usa `interpreter.dram` e callbacks de leitura/emissão
   (`macro.cpp:1343-1372`); comparar só a imagem ou os parâmetros finais é insuficiente. Testar HLE contra
   interpretador/JIT e casos com resultado esperado independente, incluindo recarga de código e pré-condição falsa.
   Fallback deve ocorrer antes de efeitos, sem executar metade em HLE e repetir no JIT. Aparecer em três jogos é
   evidência de uso/ganho, não prova nem requisito de generalidade; uma macro de um só jogo também pode ser válida.
8. **B6 não pode compactar qualquer sequência para seu último estado.** O primeiro desenho deve preservar métodos
   e ordem, inclusive draw adiado antes da escrita, dispatch, clear, leitura de macro, query, fence, troca de canal
   e ponto de publicação. Ver `future-optimizations-plan.md` 2.2. Não esperar um draw para publicar trabalho de um
   produtor de que outro canal já depende. Testar sequência sem draw, fila cheia, espera e encerramento. Só eliminar
   escritas com prova de ausência de efeitos e leitores intermediários; isso é separado de agrupar transporte.

#### 5.2.2 Ordem revisada e respostas ao planejador

**Decisão do usuário (2026-11-09):** os ensaios de compilação (B1: LTO, AVX2, PGO, clang-cl) vão para o **fim do projeto**,
depois da pipeline nova; não entram antes do pacote de draw nem junto do B7. O item 1 abaixo vale sem eles.
**Decisão do usuário (2026-11-09):** antes do pacote de draw (item 4), corrigir os jogos que hoje param (Mario Tennis, Kirby,
StarFox, Ocarina; `game-notes.md`, `ocarina-plan.md`), um subsistema diferente por jogo, cada correção como regra geral com
teste. Objetivo: ampliar a suíte e achar antes o que a pipeline nova precisa generalizar. Os contratos em curso (7.5, A3/A4)
e a validação Windows seguem.

1. **Manter o marco da L4:** R1/R2 e validação Windows continuam próprios. Em paralelo, B7 e ensaios isolados B1/B2
   podem começar antes de fechar a L4, com mesmo commit e configurações de execução nos dois braços. Não misturar
   troca de compilador/afinidade com o A/B da L4. Começar por LTO isolado, preservando opções de ponto flutuante;
   registrar flags de compilação/link efetivas e se o IPO atingiu os alvos relevantes. PGO exige treino separado da
   avaliação; AVX2 é build experimental compatível com a máquina, sem redefinir distribuição. Afinidade não exige
   rebuild se aplicada por ferramenta externa; se implementada, usar escolha de sessão na L4 e log da topologia.
   Uma rodada é triagem; aceite usa rodadas alternadas, saúde/workload/resolução iguais e métricas do `AGENTS.md` 7.
2. **Entregas pequenas próximas:** 7.7 e observação de A2, separadas. Desenhar 7.5 com os testes de query longa,
   reset guest e partições diferentes do mesmo trabalho (`gpu-contract-inventory.md` 7.5). B4 e a parte local de B3
   podem avançar conforme o novo perfil, preservando efeitos. Não juntar esses itens para um único aceite.
3. **A3 + A4, uma fatia:** integrar o consumidor de command list da 13.2 em diagnóstico, com tipos mínimos e
   adaptador do dono atual. Provar produtores/versão, conclusão, invalidação e publicação no caminho real; A/M/G e
   remap que afetem esse caminho são corrigidos ou limitam explicitamente a garantia. Os testes do modelo não
   liberam a integração por si. A5 entra só se a medição justificar, sem bloquear a fatia seguinte.
4. **Primeira fatia da pipeline:** pacote de draw na mesma thread (`future-optimizations-plan.md` 2), preservando
   submissões, com registradores e memória da posição certa. Caso obrigatório: A enfileirado → mudar registradores,
   CB/argumentos/handles para B → consumir A atrasado → A usa sua versão, B usa a sua. Incluir aliases, remap,
   recursos substituídos/em voo e caminhos de falha. Instrumentar só a evidência necessária; captura mínima de A6
   é complementar. Medir montagem, bytes retidos, custo desligado e latência, antes de adicionar outra thread.
5. **Concorrência e substituição do legado:** só após ownership, progresso/publicação, lifetime/apresentação e
   resultados de falha estarem cobertos para os caminhos migrados. Se mudar submits, exige 7.5; se ler downloads,
   exige 7.7 nesses caminhos. Seleção antigo/novo por política de sessão, sem alternar no meio de trabalho em voo.
   Migrar por consumidores, com adaptadores finos; comportamento desconhecido usa fallback declarado antes de
   efeitos. Retirar o caminho antigo por fatia após testes independentes, comparação diferencial e A/B nos três
   jogos, sem regressão de saúde/imagem/pacing e com inventário dos caminhos suportados. Não prometer 30 FPS.

**Respostas às quatro perguntas:** (1) A5 e servidor completo A6 não são base obrigatória; faltavam progresso,
encerramento, lifetime/apresentação e a fatia do pacote na mesma thread. (2) A3/A4 juntos, guiados pelo consumidor;
sem framework genérico primeiro. (3) B1/B2 podem correr como ensaios isolados, com os limites acima; não custam
necessariamente uma build e um A/B cada. (4) B5 pode ser geral por identidade/semântica do programa, sem seleção por
título; recorrência entre jogos não substitui prova.

**Implementação sugerida (retirada em 2026-11-08):** este roteiro não fecha os desenhos de contrato. A indicação de modelo e
esforço por item que estava aqui saiu junto com a recomendação de modelo (`history/model-selection.md`; o texto original está no
git, em `aa54ca0:docs/architecture-plan.md`). O que continua valendo dela: LTO isolado só depois de especificar alvos e
verificações; A3/A4, suspensão, HLE e batching só com o desenho fechado; nova decisão de arquitetura volta ao planejador e ao
revisor; capacidade maior não substitui evidência.

**Retirado desta proposta:** "o lock só consulta" (também altera rastreio); "filtro conserta a disputa" (ganho
depende da carga e do protocolo); "80% do ring é custo da macro" (inclui draws); "estados sempre recalculados"
(já há sujeira); "nada disso está ligado no build do usuário" (só defaults/exemplo conferidos); "captura localizada
e legado como oráculo" (interferência e defeitos conhecidos); "A1–A6 precisam terminar antes de começar" (gates
por caminho). São correções de premissas, sem mudança de produção.

**Validação desta revisão:** leitura do código e dos contratos citados, conferência do diff e `git diff --check`.
Nenhum harness, build MSVC, jogo ou A/B executado; não há alteração de produção a validar nesta entrega. O parecer
não fecha R1/R2 da L4 nem libera o `main`.

## 6. O que não muda

- O split frente/trás e o dono do scheduler permanecem durante as primeiras fatias. A seção 5.2 permite desenhar
  sua substituição gradual, condicionada aos contratos e testes; não autoriza trocar o dono antes deles.
- As otimizações do FE (memos, bancos, tabelas compactas, escritas seguradas, `EDEN_FLUSH_DRAWS`), até que
  algo as torne desnecessárias com A/B.
- O formato dos commits e dos docs.

## 7. Riscos

- **Custo no caminho quente:** a marcação do filtro roda onde a GPU escreve, o que inclui draws. Medir no FE.
- **Esperas novas:** cada marco de espera de host vira, no pior caso, uma espera parcial a mais na frente.
  Medir quantas por segundo no FE.
- **Falsos positivos do filtro:** páginas reaproveitadas pagam o caminho caro; medir contra bytes realmente
  diferentes.
- **Migração longa:** cada passo deixa o emulador funcionando e mais rápido ou igual; não há "big bang".

## 8. Relação com os outros planos

- `docs/gpu-produced-data-plan.md`: passos 2 a 6.
- `docs/back-thread-split-plan.md`: continua valendo para o desempenho do FE; o passo 4 conversa com os
  achados dele sobre `Drain`.
- `docs/future-optimizations-plan.md`: preparação (sem obrigação agora) para separar engine e rasterizador,
  descriptor sets persistentes por banco e heap bindless; os fatos compartilhados (versão de bytes, geração de
  descritor, mapeamento, tempo de vida, dependência, processamento, conclusão, publicação) e o que conferir nas
  interfaces destes contratos para não ficarem específicos de command lists.

## 9. Perguntas abertas (revisão 1)

1. O filtro de 1 bit basta como classificação conservadora, com as versões só nas transferências? (A
   revisão respondeu que sim para começar; fica a confirmar com os falsos positivos medidos.)
2. Que granularidade as transferências precisam: faixas exatas do cache, ou subblocos fixos?
3. Como invalidar bits e transferências quando o espaço da GPU é remapeado?
4. Que efeitos do nível High faltam no inventário do passo 1, além dos listados na seção 3.5?
5. O replay deve começar pela captura no nível do GPFIFO com estado inicial coerente, ou por um subconjunto
   (um único draw com seus recursos)?
6. **Tempo observado pelo jogo.** O controle de resolução dinâmica do Ocarina se guia pelo tempo de GPU
   medido e fica no piso de 854x480 sob emulação (Lichii 99ac3d5, descrito pelo usuário, não li o commit).
   Que tempo de GPU e de frame o jogo deve observar, e isso pede um contrato próprio ou cabe no de
   apresentação (seção 2.2)? Sem desenho ainda. Onde este fork produz esses tempos está localizado em
   `docs/gpu-contract-inventory.md`, seção 7 (pendência P1).

## 10. Revisões: o que mudou e por quê

| Ponto da revisão | Mudança |
| --- | --- |
| Versões por página e átomos relaxados não formam protocolo (escritor na fila, conclusão na GPU, publicação, download antigo, faixas parciais) | A tabela virou filtro de 1 bit; a autoridade fica nos caches; transferências com faixas, posição do produtor, fence e publicação (3.2) |
| `WaitFor` não autoriza a frente a usar caches | Regra de dono na 3.3: consultas e flushes só na thread de trás, com resultado publicado |
| "Aprendido" para comandos aceita corrupção que persiste | Princípio 6; `list_fetch` sem modo aprendido (3.5) |
| Marcar escritas acontece no caminho de draws | Corrigido em 3.2 e 7; deixa de ser "fora do draw" |
| "Uma leitura atômica" não é custo zero; idempotência é efeito, não custo | Seção 0 e princípio 1 reescritos |
| BDA é projeto maior, não fallback | 3.4 rebaixado a estudo; alternativa menor para atômicos de append |
| Accurate não é "todas as políticas em exact" | Inventário dos efeitos do High antes de qualquer preset (3.5) |
| Replay precisa de estado coerente; lavapipe só funcional; métrica de pixels | 3.7 reescrita |
| Memória global também pode ir ao buffer errado | Seção 1 corrigida |
| Contagem de 19 variáveis sem critério | Critério e lista na seção 1 |
| Ordem: diagnóstico e protocolo antes da arquitetura global | Seção 5 reescrita conforme a revisão |
| (revisão 2) Posição no ring não é dependência satisfeita | 3.3 e passo 4 da seção 5 |
| (diretriz do usuário) Segurança antes de desempenho, com orçamento | Seção 0, princípios 9-11, seção 12, passo 1b |
| (revisão 3) Timeout com `continue` por padrão não é seguro | 12.2 c: padrão `suspend` (canal suspenso com diagnóstico); `continue` só explícito |
| (revisão 3) Pular um item depois de exceção exige recuperação definida | Princípio 12; 12.2 b: fase de validação sem mudança de estado; depois dela, suspender o canal ou reconstruir |
| (revisão 3) Leitura velha da CPU também pode ter efeito persistente | 12.3: `cpu_buffer_read=learned` é concessão existente, não política segura |
| (revisão 3) Escalar não desfaz leituras anteriores | 12.2 d e 12.4: o verificador é diagnóstico; a sessão é marcada como possivelmente comprometida |
| (revisão 3) Meta "só ISA" forte demais | Seção 0: descoberta vira regra geral do hardware, com teste, na camada do contrato |
| (revisão 3) Contratos explícitos de memória, sincronização e apresentação | Seção 2.2, com a declaração obrigatória de cada extensão |
| (revisão 3) Três evidências de robustez; protótipo pequeno | Seção 13 |

## 11. Teste com casos reais: os Zeldas do Lichii

Os commits do Lichii para Hyrule Warriors: Age of Imprisonment e para "Ocarina" (o Zelda que eles chamam
de "green-hat kid adventure") servem para testar a promessa da seção 0. Classificação (lida nos commits,
não reproduzida):

| Commit | O que corrige | Camada | Com esta arquitetura |
| --- | --- | --- | --- |
| b328477, c9ebb5c (shader), e442211, fc517e3, 982cab9, a10e013 | Formas de shader, sombreamento de registradores (porta da casa do Link com NaN) | L0 | Continua por jogo, como esperado |
| b6706b0 | `WaitIfEqual64` (arbitragem tipo 3) no kernel | Serviços/kernel | Continua por jogo, como esperado |
| 9e33027 | Primeira escrita: argumentos de draw de 4 palavras em página nova, lidos antes de o compute rodar; contornado esperando escritores só em entradas de até 8 palavras | L1/L2 | Coberto pelo protocolo de dependências, sem limiar de tamanho (é o contraexemplo da revisão 2, item 2, num jogo real) |
| b13c4c1 | Escrita da CPU ao lado de bytes da GPU na mesma página; o rastreio por página perdia os bytes da GPU | L1 | Coberto pela autoridade por faixas exatas (3.2), não por página |
| 3165a2b (#103) | Desempenho da correção anterior (Ocarina: thread de trás esperando 60% do tempo) | L1 | O mesmo item: com faixas exatas, a escrita da CPU vai ao buffer sem download. Agora também fonte do caso `pending_download_vs_cpu_write` do harness (download antigo pendente contra escrita nova da CPU) |
| b8c812b | Gathers do upscaler 1080p do Ocarina (descrito pelo usuário; não li o commit) | L0 | Continua por jogo, como esperado; **fonte para o corpus de shaders** |
| 9feec26 | Espera de eventos `MWAITX` no host (descrito pelo usuário; não li o commit) | Infraestrutura | Não é por jogo: é infraestrutura do host, fora das camadas de coerência |
| 99ac3d5 | Patch de executável embutido, por título e build id, que desliga a resolução dinâmica (descrito pelo usuário; não li o commit) | L5 (patches/plugins) | **Exemplo para a camada de patches/plugins** (3.6): código por título, desligável, com log. Não prova nada de coerência nem de sincronização. Ver a pergunta 6 da seção 9 |
| 15126fb | Downloads pendentes da mesma faixa se confundindo (device lost) | L1 | Coberto pelas transferências com faixas e versão próprias (3.2); fonte do caso `pending_download_single_set` do harness (um conjunto por download) |
| 92a1a0f | Draws com contagens de lixo quando o compute produtor foi rejeitado | Princípio 4 | Vira regra geral: consumidor de produtor rejeitado falha fechado |

Resumo: de 15 commits, 8 são o trabalho esperado (ISA, kernel e o corpus de shaders), 1 é infraestrutura do
host, 1 é um patch por título (exemplo da L5) e 5 são contornos de coerência e ordem que esta arquitetura
pretende tornar desnecessários. "Pretende": nada disso está implementado, e o protocolo
ainda tem perguntas abertas (seção 9 e `docs/gpu-produced-data-plan.md`, seção 7).

Este fork: o `WriteMemory` daqui não baixa a página (`buffer_cache.h:132-138`), então o b13c4c1 não se
aplica como está. O upload de páginas marcadas pela CPU **não** sobrescreve bytes da GPU no mesmo buffer
(`SynchronizeBuffer` subtrai as faixas exatas, `buffer_cache.h:1993-2000`; resposta e ressalvas em
`docs/gpu-contract-inventory.md`, 4.3). Esse é o caso dirigido "escrita parcial de página" do outro plano.

## 12. Proteção antecipada

A diretriz é antecipar os problemas e se proteger deles antes que aconteçam. Três tipos de proteção, da mais
forte para a mais fraca: **prevenir** (o modo correto por padrão), **conter** (um erro vira trabalho pulado e
contado, não crash) e **detectar** (o emulador percebe sozinho e escala para o modo seguro).

### 12.1 Orçamento de desempenho

Proposta, para o usuário confirmar ou mudar: cada item de segurança pode custar até **5% de draws/s** na
praça e no palácio do FE, e a soma dos itens até **10%**, sempre medido e registrado no doc do item. Acima
disso, a decisão é do usuário. Com a praça em ~21 FPS e o FPS em degraus (30/24/22/20), 5% de draws/s pode
aparecer como a perda de um degrau em parte dos frames; o número observado também é registrado.

**Desde 2026-11-10 (`AGENTS.md` 4):** o orçamento vale nos dois sentidos e em cada jogo de referência que passa pelo
caminho, não só no FE. Um mecanismo exato que o estoura num jogo real não fica como padrão a esse custo (primeiro caso
medido: os segmentos de oclusão no Ocarina, `gpu-contract-inventory.md` 7.5.26).

### 12.2 Mecanismos

| # | Mecanismo | Tipo | Hoje neste fork (verificado) | Proposta |
| --- | --- | --- | --- | --- |
| a | Guardas no ponto de consumo | conter | Nenhuma guarda geral; só um `ASSERT` nas macros HLE do Switch 1 (`macro.cpp:112`) | Contagens de vértices e índices contra o tamanho dos recursos ligados, argumentos indiretos, tamanhos de alocação (o caso do `QuadIndexBuffer` do Lichii 92a1a0f): valor impossível = draw pulado, log com limite e contador por motivo |
| b | Contenção de exceções nas threads da GPU | conter | Exceções de shader são capturadas (`vk_rasterizer.cpp:392`, `vk_pipeline_cache.cpp`); o laço da thread de trás do split não captura nada | Cada item de trabalho (draw, dispatch, cópia) tem uma **fase de validação**, que lê estado e confere entradas sem mudar nada, e uma **fase de efeito**. Exceção na validação: item pulado, contador, log; o estado continua consistente. Exceção na fase de efeito (caches, registradores ou comandos já mudados): o canal é **suspenso** com diagnóstico (o resto do emulador segue respondendo e o log diz o que estava em curso). Reconstruir o contexto (invalidar os caches do canal e recomeçar no próximo frame) é uma extensão futura, com teste próprio. Continuar depois de uma exceção na fase de efeito é opção explícita de compatibilidade |
| c | Esperas com limite | conter | Acquires esperam sem limite; o `acquire_timeout` é TODO (`puller.cpp:293`) | Toda espera nova (a espera real do syncpoint, por exemplo) tem limite. Ao estourar, a dependência **continua não satisfeita**: o padrão é `suspend` (o canal fica estacionado, com diagnóstico do que esperava, quem poderia satisfazer e o valor atual) e a espera continua sendo reavaliada; `continue` (seguir sem a dependência) é opção explícita de compatibilidade, e `abort` serve à depuração |
| d | Verificador por amostragem | detectar | Não existe | Em builds normais, 1 de cada N consumidores candidatos (listas, macros, argumentos indiretos) é comparado com a versão coerente, por cópia assíncrona da GPU para um buffer privado. É **diagnóstico**: uma diferença gera log com os detalhes, marca a sessão como **possivelmente comprometida** no relatório e escala aquele consumidor para o modo exato até o fim da sessão (princípio 10). Isso protege as leituras seguintes, mas **não desfaz** as anteriores; o relatório recomenda reabrir o jogo, e a política escalada pode ser gravada na configuração do jogo só com o consentimento do usuário |
| e | Relatório de saúde | detectar | `EDEN_BACK_THREAD_STATS` mede tempo, não saúde | Um bloco curto no log a cada 60 s e no fim da sessão: escaladas, rejeições por estágio, draws pulados por motivo, escritas perdidas, esperas estouradas, políticas em vigor. O usuário manda esse bloco em vez do log inteiro |
| f | Fuzz da entrada de comandos | prevenir | Não existe | No harness dos casos dirigidos: listas mutadas e aleatórias contra `DmaPusher` e puller reais; critério: sem crash, sem travar, sem estado corrompido depois de uma lista inválida |
| g | Modo verificação | detectar | Havia verificação das cópias de registradores do split (`EDEN_GPU_SPLIT_VERIFY` no `docs/history/eden-fefw-perf-handoff.md`), removida na limpeza | `EDEN_VERIFY=1`: invariantes dos caches (faixas da GPU contra o rastreio), cópias de registradores da frente, versões das transferências; caro, só para investigação |
| h | Corpus, casos dirigidos e (depois) replay | prevenir | Testes de shader existem | Rodam na nuvem a cada mudança de núcleo, antes de chegar ao usuário |

### 12.3 O que muda nos padrões

- `list_fetch`: o candidato inicial a padrão é `exact-drain`, depois de corrigida a validade das transferências e validado o protocolo completo: produtores cobertos, cópia ordenada na posição da entrada, conclusão na GPU e publicação. O drain sozinho não garante coerência.
  A regra por dependências permanece experimental. Ela só pode substituir `exact-drain` nos caminhos em que uma condição verificável garanta a mesma versão dos bytes; nos demais, o consumidor recorre ao caminho conservador.
  Se o custo do caminho validado exceder o orçamento (12.1), a pendência é registrada e qualquer opção de compatibilidade fica explícita e opt-in. O custo não transforma um caminho potencialmente incorreto em exato.
- `macro_params`: mesma regra de `list_fetch`.
- `cpu_buffer_read=learned` é uma **concessão de precisão que já existe** (no Vulkan, a primeira leitura
  pela CPU de um buffer escrito pela GPU não baixa nada, `vk_rasterizer.cpp:883-908`), não uma política
  comprovadamente segura. Um dado velho pode decidir uma alocação, um endereço ou uma sequência de comandos
  do jogo, com efeito persistente. Fica como padrão por custo: o modo `fence` (baixar nas fences tudo o que a
  GPU escreveu) custou ao Eglantine 250-330 MB/s de cópias e ~7% na preparação de draws (NX2_NOTES, linha
  131, medido por eles). Antes de mudar o padrão, medir o `fence` (ou um meio-termo) contra o orçamento. Até
  lá, a concessão fica declarada no relatório de saúde.

### 12.4 Limites

- Detectar não é prevenir nem recuperar: o verificador pega um problema novo depois de algumas ocorrências
  e só protege o que vem depois. Uma sessão em que ele encontrou diferença pode já estar corrompida. Por isso
  ele é a última linha, não a primeira.
- Suspender um canal deixa o jogo parado naquele ponto. É o comportamento certo quando a alternativa é
  executar comandos com estado inconsistente, e o diagnóstico precisa dizer o bastante para virar uma regra
  ou um teste.
- Guardas no consumo evitam crash e device lost, mas um draw pulado ainda é imagem errada; o relatório de
  saúde é o que transforma isso em diagnóstico.
- Conter exceções pode esconder bugs; por isso cada contenção conta, loga e aparece no relatório.

### 12.5 Defeitos de imagem silenciosos: o que os quatro casos demorados pedem (planejador, 2026-11-13; pergunta do usuário; proposta, nada implementado)

**Os casos:** a porta "lava" e as folhas ausentes do Ocarina, a sombra e a luz, a metade preta da tela, os flashes e as
cunhas. **A forma comum** (`native-shader-gaps.md` S16.9): um caminho de degradação que produz saída válida e errada sem
dizer nada. **Por que demoraram:** o sintoma fica longe da causa (um registrador errado vira NaN, que vira bloom, que vira
"porta de lava"); a detecção dependia do olho do usuário depois de um build; e a resposta já estava no fork de referência
enquanto se montava hipótese própria (em 2026-11-13, dois saíram em uma hora por busca no histórico dele).

**Regra de custo:** nada disto pode custar no caminho por draw. Cada mecanismo abaixo roda em um destes lugares: na nuvem;
na tradução do shader (uma vez por programa); no ramo de falha (só quando o defeito acontece); ou desligado até alguém
ligar. É o que distingue esta lista do verificador por amostragem de 12.2 (d), que custa em execução.

| # | Mecanismo | Pega qual caso | Onde roda (custo em jogo) | Estado |
| --- | --- | --- | --- | --- |
| A | **Paridade com a referência por commit de correção.** O histórico completo dela está guardado; cada commit de correção em `shader_recompiler` e `video_core` desde 2026-10-15 (1.149; ~400 citam o Ocarina) vira uma linha: sintoma descrito, arquivos, "temos, não temos, não se aplica". Transforma o desconhecido numa lista finita | todos os quatro tinham correção lá | nuvem (zero) | não existe; a busca manual por sintoma achou M15, M16 e M17 (`native-shader-gaps.md` S16.20) |
| B | **Oráculo de descritores.** O tradutor da referência, que já compila na nuvem (`tools/native-ir-diff`), gera uma vez, para cada programa do zip, o resumo do que ele liga (buffers de storage, texturas, tamanhos, recursos usados); o nosso é comparado a cada entrega. "Ela liga 3 buffers neste programa, nós 2" aparece sem jogo | folhas, luz e sombra (buffer não ligado); metade preta | nuvem (zero) | não existe; o `native-ir-diff` compara IR, não o resumo |
| C | **Invariantes do lowering sobre o zip.** O verificador de vazamento de registrador e os registradores declarados com ponto único de leitura (`native-shader-gaps.md` S16.20.2) | porta | nuvem e tradução (zero) | pedido; em fila |
| D | **Um canal único de degradação na tradução.** Todo desvio do tradutor e do backend (corte, padrão, recurso do dispositivo ausente) passa por um lugar: recusa com motivo, ou fica registrado no programa com um nome e uma contagem. Hoje são ~15 pontos, cada um do seu jeito (`native-shader-gaps.md` S16.16) | flashes e cunhas (perfil sem o estágio); o que vier | tradução (zero por draw) | não existe |
| E | **Contadores só no ramo de falha, na ligação.** Buffer nulo por motivo (ponteiro não mapeado, tamanho zero), ligação cortada por teto, vista de imagem nula com endereço válido, dispatch descartado. O caminho saudável não ganha nenhuma instrução | metade preta (teto de 8 MiB); folhas | execução, só quando falha | parte existe no caminho nativo; M-5 e M-6 de S16.16 abertos |
| F | **Relatório de saúde** (12.2 (e), estendido): no fim da partida, um bloco com D e E somados por motivo e os programas envolvidos. Uma partida saudável imprime zeros; qualquer número diferente de zero é o primeiro lugar a olhar | todos, como triagem | fim da partida (zero) | não existe |
| G | **Vigias sob demanda, portados da referência**, desligados por padrão: o dump de quadro (por dispatch e draw: o que estava ligado, o que foi descartado, leituras de volta), o vigia de flash (acha o quadro estourado curto demais para capturar à mão) e um vigia de NaN (qual programa escreveu NaN em qual saída) | porta (NaN), flashes, luz | zero desligado | não existe aqui; a referência tem os dois primeiros (`cafd28d7dc`, os commits "frame dump") |
| H | **Rota fixa com imagem de referência.** Os mesmos 4 ou 5 pontos por jogo, capturados a cada build, ao lado das capturas da referência já arquivadas em `docs/logs/`. É para a imagem o que o CSV de quadros é para a velocidade | regressão de qualquer um | fora do jogo (zero) | capturas avulsas existem; a rota não |

**Qual referência (usuário, 2026-11-13: "o Fritchii é focado no Ocarina; o Lichii é mais generalista").** A e B usam o
**Lichii** (`xDarkWindx/xLichx`, `nx2`) como fonte principal: é o generalista, vale para todos os jogos e é de onde vêm
quase todas as correções que o Fritchii carrega. O Fritchii entra como segunda fonte para o Ocarina. Uma diferença que
só existe no Fritchii é lida antes de virar item: se depende de título, de hash de shader ou de chave `EXP`, é ajuste do
jogo e não se porta como código (`AGENTS.md` 4). Conferido em 2026-11-13 no `xLichx` `87d84d51`: as três diferenças
achadas hoje (M15, M16 e M17 de `native-shader-gaps.md` S16.20) existem também no Lichii, logo são mecanismo geral.

**Ordem proposta:** A e B primeiro (só nuvem, acham o que já está errado hoje); C está em fila; D, E e F juntos, como um
bloco de código do emulador com revisão e build do usuário; G quando o primeiro defeito novo pedir; H quando o usuário
voltar a rodar.

**Limite:** isto reduz o tempo até a causa e fecha classes conhecidas. Não substitui a comparação com o hardware real, e
A e B valem enquanto a referência renderizar certo o jogo em questão.

### 12.6 Blocos de refatoração: o levantamento amplo e a ordem (planejador, 2026-11-14; pedido do usuário de 2026-11-13; levantamento de leitura por subagente em `9d42509c`, contagens dele por `wc` e `grep`, não repetidas pelo planejador)

**Estado depois da revisão de 2026-11-14 e do delta dos dois bloqueantes (código integrado no `dev`, 12.6.15):**

| Item | Estado | Quem age | Parecer |
| --- | --- | --- | --- |
| R1 (refatoração) | `aprovado`; R1-B3 fechado e R1-D1 incorporada; validações de produto seguem o lote existente | usuário | 12.13 |
| R2/R3/R4 | `aprovado`; integrado, falta build/validação | usuário | 12.6.11; 12.6.15–12.6.16 |
| R5 | `aprovado`; R5-B1 fechado, falta Windows/custo | usuário | 12.6.16 |
| R7 | `aprovado`; integrado com 7.9-B9 corrigido, falta build/validação | usuário | 12.6.16; `gpu-contract-inventory.md` 7.9.57 |

**Critérios do levantamento** (das causas raiz dos defeitos demorados, `native-shader-gaps.md` S16.20.2): (1) conhecimento
escrito à mão em mais de um lugar que precisa concordar; (2) padrão permissivo para o desconhecido; (3) verificador que
herda a suposição do que verifica; (4) decisão presa em arquivo que a nuvem não compila e que caberia em cabeçalho puro
com harness; (5) degradação sem canal; (6) ambiente ou configuração lidos fora da camada de políticas.

**O que já está feito e não entra:** o lowering dividido e com operandos declarados (`lowering/*`, S16.28); o orçamento de
log zerado por partida (`common/log_budget.h`); contadores de falha parcial no `Shader::Info` e no binding nativo.

**Blocos, na ordem recomendada. Independentes entre si; comportamento idêntico salvo dito; cada um em commits próprios.**

| # | bloco | critério | onde | tamanho | o que tira | prova de comportamento idêntico | nuvem |
| --- | --- | --- | --- | --- | --- | --- | --- |
| R1 | **revisão única de tradução e impressão digital do zip** | 1, 3 | `CACHE_VERSION` de `vk_pipeline_cache.cpp` e `gl_shader_cache.cpp`, hoje acertados por comentário (cinco subidas em seis dias; uma esquecida, S16.29) | pequeno | cache de shaders velho escondendo uma correção (`AGENTS.md` 11) | os dois números iguais aos de hoje; a impressão digital acusa saída mudada sem a revisão subir | sim |
| R2 | **tabela única das famílias de opcode global** | 1, 2 | `global_memory_to_storage_buffer_pass.cpp`: `IsGlobalMemory`, `IsGlobalMemoryWrite`, `GlobalToStorage`, `GlobalWriteWidth` | pequeno | opcode global novo que cai num `default: return false` e fica sem rastreio, calado | equivalência contra os quatro `switch` congelados, para todo opcode | sim |
| R3 | **o mapa dispositivo → `Profile`/`HostTranslateInfo` num cabeçalho puro** | 1, 3, 4 | construtor do `PipelineCache` do Vulkan e `compute_profile`; a réplica de `native_shader_captured.cpp` (S16.33) | médio | réplica que precisa concordar com o produto; teste que não executa o código do produto | os dois arquivos de fatos dão os mesmos `Profile` e host de antes, campo a campo; o zip inteiro com módulos iguais nos dois hosts | o cabeçalho sim; o preenchimento a partir do `Device`, só `msvc-check` |
| R4 | **canal único de degradação da tradução** (mecanismo D de 12.5) | 5, 2 | 35 avisos soltos em `backend/spirv/*` e `ir_opt/*`; os campos soltos do `Shader::Info`; os `Note*` de `shader_cache.cpp` | médio | S16.16 inteiro (caminhos que degradam sem contador); aviso repetido por instrução | IR e SPIR-V iguais no zip; só mudam log e contadores | sim para a tradução |
| R5 | **contadores no ramo de falha da ligação e relatório de saúde no emulador** (E e F de 12.5) | 5, 4 | ramo NVN de `StorageBufferBinding`, `VisitImageView`, `CreateImageView`; `video_core/health.h` novo | médio | metade preta (O1f), folhas, "flashes": binding ou view nula sem contagem | só soma contadores em ramos que hoje já devolvem nulo | o cabeçalho sim; os três sítios não |
| R6 | decodificação do handle de textura: cinco cópias para um cabeçalho | 1, 4 | `read_handle` e `cbuf_handles` dos pipelines do Vulkan e do OpenGL | pequeno a médio | handle com deslocamento errado numa das cópias | diferencial contra as cinco formas congeladas | o cabeçalho sim |
| R7 | dividir o passe de storage (1.706 linhas) em unidades | 4 | o mesmo arquivo de R2 | grande, mecânico | cada fase de M17 edita o mesmo arquivo; o provador de alcance sem harness próprio | IR igual no zip | sim |
| R8 | mapas do `RuntimeInfo` (topologia, comparação, tesselação) | 1, 2 | `MakeRuntimeInfo` dos dois backends | pequeno | mapa duplicado, `default` que escolhe um valor | tabela exaustiva | sim |
| R9 | `getenv` fora da L4 (~19 sítios, 17 chaves) | 6 | `vk_rasterizer.cpp`, `buffer_cache.h`, `compact_texture_table.h` e outros | pequeno a médio | Smell-D13 | mesma leitura, mesmo parser | `policy-harness` |
| R10 | dividir `native_shader.cpp` (17.769 linhas, 480 casos) | 3 | o arquivo de testes e os scripts que o constroem | médio, mecânico | Smell-D12 | mesma lista e mesmas contagens caso a caso | sim |
| R11 | `BackStats::Report` em formatadores com teste dourado | 4 | `back_thread_stats.cpp` (776 linhas) | médio a grande | custo de mexer; sem defeito documentado | texto igual | parcial |
| R12 | padrões permissivos em conversões de enum | 2 | `maxwell_to_vk.cpp`, `vk_texture_cache.cpp`, `surface.cpp` | levantamento antes | classe "cor/flash", sem ocorrência medida | — | parcial |

**Não vale tocar agora:** dividir `texture_cache.h` e `buffer_cache.h` em vários arquivos (a nuvem não os compila e não há
prova de identidade; continuar extraindo **decisões** para cabeçalhos puros); `GraphicsPipeline::ConfigureImpl` (828
linhas no caminho de todo draw: a única parte pura grande é R6); o que é herdado e estável.

**Forma fechada dos quatro primeiros (o que o codador lê).**

- **R1.** `shader_recompiler/translation_revision.h` com `TRANSLATION_REVISION` e o histórico das subidas (os comentários
  de hoje mudam para lá). Cada backend passa a `CACHE_VERSION = <base própria> + TRANSLATION_REVISION`, **com os mesmos
  números de hoje** (46 e 24). Mudança da saída do tradutor sobe a revisão (os dois caches); mudança só de um backend
  (como o limite de compute de 7.9.50) sobe a base dele. **Impressão digital:** ferramenta que roda o caso oculto sobre
  o zip com os fatos da RTX, resume IR e módulos num digest e o guarda com a revisão num arquivo do repositório; o modo
  `check` falha quando o digest muda com a revisão igual, dizendo quais programas mudaram. Entra no mínimo de toda
  entrega que toca `shader_recompiler/` (o planejador acrescenta a linha em `AGENTS.md` 6 e 11 ao integrar).
- **R2.** Uma tabela (X-macro ou vetor `constexpr`) com as colunas {opcode global, par de storage, largura, é escrita}
  gera as quatro funções. Teste: todo opcode de `opcodes.inc` cujo nome contém `Global` está na tabela, com par
  existente; equivalência contra cópias congeladas dos quatro `switch` para todo opcode. Um opcode global fora da
  tabela vira erro de compilação ou de teste, não `false`.
- **R3.** `video_core/host_shader_caps.h` puro: `DeviceCaps` (os fatos que o construtor lê do `Device`, com o nome do
  fato), `ProfileFromCaps`, `HostFromCaps`, `ComputeProfileFromCaps`, com as regras de driver que hoje estão no
  construtor e uma vista das políticas e do limite de compute como parâmetro (sem estado global). O construtor do
  Vulkan preenche o `DeviceCaps` com os getters, um para um, e chama as funções. O caso oculto preenche o `DeviceCaps`
  pelo arquivo de fatos e chama **as mesmas funções do produto**; some da réplica o que era cópia do construtor, e fica
  declarado o que continua réplica (as regras de `vulkan_device.cpp`). OpenGL não muda.
- **R4.** `shader_recompiler/degradation.h`: lista única (nome, gravidade), contagem por programa no `Shader::Info`
  (os campos soltos de hoje viram entradas), `ctx.Degrade(...)` no lugar de cada aviso solto, um aviso por programa com
  o hash em `shader_cache.cpp`, com orçamento de log. `default:` do backend que hoje segue calado passa a contar. Primeiro
  consumidor: M-1 de S16.16 (controles de ponto flutuante pulados na NVIDIA). Nenhuma mudança de IR nem de SPIR-V.

**Onde entram:** na branch `refactor-lowering`, **fora do `dev`** até o build da fase 2 de M17 compilar e rodar (o `dev`
já tem código que o MSVC nunca viu; não se empilha mais em cima). R1 a R3 primeiro, depois R4 e R5.

#### 12.6.1 Relato: R1, revisão única de tradução e impressão digital do zip (codador, 2026-11-14; `a4a82e49..6cf77d5f`)

```text
Item: R1. Commits: `51133b6a..6cf77d5f` (2 commits, branch `refactor-lowering`). Relato: `architecture-plan.md` 12.6.1.
Harnesses: fingerprint.sh write duas vezes na árvore (arquivo idêntico: 1.899 programas, 1.766 módulos, 1.766 linhas do relatório, digest 30824a19…); caminhos de check (OK, FAILED, revisão movida, só a base do Vulkan movida, STALE, arquivo malformado) conferidos; o static_assert compilado sozinho (base 39 compila, 40 falha).
Mutações: 1 de 1 derrubada: FoldIMul32 (constant_propagation_pass.cpp) sem dobrar o produto por 1 faz check falhar (saída 1) nomeando 5 computes do Ocarina (3 com módulo e relatório, 2 só módulo); desfeita.
msvc-check: 3 file(s): 2 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s) (contra `51133b6a`).
Não compilou na nuvem: `vk_pipeline_cache.cpp` (sintaxe pelo msvc-check), `gl_shader_cache.cpp` (not checked: glad).
Só o Windows confirma: que os dois caches carregam com as mesmas versões de antes (Vulkan 46, OpenGL 24), sem descartar o cache do usuário.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado.
Lacunas locais decididas: as bases (abaixo); o digest sem o IR; um arquivo só; os códigos de saída do check.
Parei por: fim da entrega.
```

**O que mudou.** `shader_recompiler/translation_revision.h` tem `TRANSLATION_REVISION = 7` e o histórico das subidas (os
comentários de `vk_pipeline_cache.cpp` foram para lá). `CACHE_VERSION = CACHE_VERSION_BASE + TRANSLATION_REVISION` nos dois
backends: Vulkan `39 + 7 = 46`, OpenGL `17 + 7 = 24`, com `static_assert(TRANSLATION_REVISION != 7 || CACHE_VERSION == 46)` (e
`24`), que segura a igualdade deste commit sem obrigar quem subir a revisão a mexer nele. **Bases (decisão local, verificado
pelo histórico dos comentários e de `native-shader-gaps.md` linha "38 → 39 no Vulkan e 17 → 18 no OpenGL"):** as sete subidas
conjuntas desde a 38/17 são a revisão 1 a 7; a subida só do Vulkan (46, limite de compute de 7.9.50) é a base 38 → 39.

**Impressão digital.** `tools/native-shader-harness/fingerprint.sh check|write [arquivo]` (com `fingerprint.py`): monta os
objetos (o `ir_suite.sh` e o backend do `native-mesh-harness`, que ganhou `NATIVE_MESH_BUILD_ONLY=1` em vez de uma cópia da
receita), extrai o zip inteiro, roda o caso oculto `[.native-shader-captured]` com ambiente limpo (`env -i`: sem `EDEN_POLICY`
nem outra `EDEN_*` de quem chama), os fatos da RTX, o limite de compute do caso (128, o que o Vulkan passa), `EDEN_NATIVE_SPIRV_CHECK`,
`EDEN_NATIVE_SPIRV_OUT` e `EDEN_NATIVE_INFO_REPORT`. Digest por programa (todo `.ash` do zip; parte que a rodada não produziu é
`-`) do módulo e da linha do relatório do `Info`; o arquivo `docs/dumps/translation.fingerprint` (131 KB, um arquivo só,
ordenado) guarda a revisão, a versão do cache do Vulkan, o `sha256` do manifesto e dos fatos, os totais do caso e um digest
geral. `check`: 0 igual ou revisão/base movida (diz "regenerate"); 1 saída mudou com revisão e versão iguais (lista programa e
parte) ou arquivo malformado; 2 STALE (zip ou fatos mudaram; nada comparado por programa). **O IR ficou de fora (decisão local):**
o dump de IR do zip passa de 1 GB e encheu o disco da sessão; o módulo é a saída que um cache velho guardaria. As 14 falhas
conhecidas do caso (7.9.47) entram na impressão como programas sem módulo e nos totais. **Tempo:** ~50 s por execução depois do
primeiro build (caso: 47 a 48 s); o primeiro build, ~5 min em 4 núcleos (backend ~2 min). Reaproveitado: `ir_suite.sh`, o
backend do `native-mesh-harness`, `shader_zip.py extract`, o caso oculto como está; procurado e não servia: `native-lowering-diff/proof.sh`
(digere o lowering, não a tradução).

**O que `AGENTS.md` deveria dizer (o planejador acrescenta; não editei).** Seção 6, na tabela recorrente: "Impressão digital da
tradução | `NATIVE_MESH_SIRIT=… sh tools/native-shader-harness/fingerprint.sh check` | `OK`; saída 1 lista os programas cuja
saída mudou sem subir a revisão; STALE pede `write` quando o zip ou os fatos mudaram; ~1 min", e no mínimo do codador: "toda
entrega que toca `shader_recompiler/` roda o `check`". Seção 11, a armadilha do cache: "Quem muda a saída da tradução sobe
`TRANSLATION_REVISION` (`shader_recompiler/translation_revision.h`), que move os dois `CACHE_VERSION`; mudança que só um backend
vê sobe o `CACHE_VERSION_BASE` dele; nos dois casos, `fingerprint.sh write` e o arquivo novo no mesmo commit. Quem muda o zip
(`add`, `drop`) também regenera o arquivo."

**Não rodou:** Windows; o `check` contra a base `51133b6a` (lá não existe a revisão; a tradução não muda neste bloco: só os
números são reescritos).

#### 12.6.2 Relato: R2, tabela única das famílias de opcode global (codador, 2026-11-14; `6e0820c3`)

```text
Item: R2. Commits: `6e0820c3` (1 commit, branch `refactor-lowering`). Relato: `architecture-plan.md` 12.6.2.
Harnesses: ir_suite [global-memory-opcodes]: 3 casos / 3.392 asserções; ir_suite global_address_tracking.cpp: 1 caso / 3 asserções; native_shader.cpp caso a caso (475 casos) em `51133b6a` e na entrega: os mesmos 473 passam e os mesmos 2 dão SIGSEGV (código não ligado, nos dois); impressão digital do zip igual (digest 30824a19…, 1.766 módulos).
Mutações: 6 de 6 derrubadas: largura de WriteGlobal64 (asserção); IsGlobalMemoryWrite sem olhar o tipo (asserção); linha removida (erro de build no static_assert); linha removida com o assert desligado (asserção, 2 casos); tipo Atomic como Write com o assert desligado (asserção); MayHaveSideEffects sem WriteGlobal128 (asserção). Controle: 3 de 3 passam.
msvc-check: 6 file(s): 5 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s) (contra `51133b6a`, árvore com R1 e R2).
Não compilou na nuvem: nenhum (o passe e o cabeçalho compilam no ir_suite).
Só o Windows confirma: nada além do build.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (o passe roda na tradução; a consulta passa de switch a índice constexpr por opcode).
Lacunas locais decididas: o lugar da tabela (cabeçalho próprio); o Replace também lê a tabela; MayHaveSideEffects fica com a sua lista e um teste.
Parei por: fim da entrega.
```

**O que mudou.** `shader_recompiler/ir_opt/global_memory_opcodes.h`: `ROWS` (50 linhas: opcode global, par de storage, tipo
`Load`/`Write`/`Atomic`, largura escrita; 0 nas cargas), índice `constexpr` por opcode e `Find`, `IsGlobalMemory`,
`IsGlobalMemoryWrite`, `GlobalToStorage`, `GlobalWriteWidth` (as duas últimas lançam `InvalidArgument` com o texto de antes).
Um `static_assert` (`TableMatchesOpcodes`) derruba o build quando um opcode de `opcodes.inc` com `Global` no nome não tem
linha, uma linha aparece duas vezes, o par não é o mesmo nome com `Storage`, ou o tipo e a largura não batem com o nome. O
passe mantém `IsGlobalMemory(inst)` e `IsGlobalMemoryWrite(inst)` como invólucros e o `Replace` despacha pelo tipo da linha.

**Decisões locais.** (1) A tabela foi para um cabeçalho, não para o `.cpp` do passe: as funções estavam num namespace anônimo
e o teste precisa chamar as do produto. (2) **O `Replace`** do passe era um quinto `switch` da mesma família (carga, escrita,
atômico) e passou a ler a tabela; o teste compara com a cópia congelada dele também. (3) **A lista de
`IR::Inst::MayHaveSideEffects` (`microinstruction.cpp`)** é da mesma família só em parte: lista todo opcode com efeito
colateral (shared, storage, local, atributos…). Não foi para a tabela; o teste confere que as entradas globais dela são
exatamente as linhas `Write` e `Atomic`.

**Teste.** `src/tests/video_core/global_memory_opcodes.cpp` (`[global-memory-opcodes]`): para todo opcode, as quatro funções e
o tipo do `Replace` contra as cópias congeladas (de `51133b6a`); todo opcode `…Global…` com a sua linha e o par de mesmo nome;
`MayHaveSideEffects` contra as linhas de escrita. Contagens: 50 globais, 43 de escrita.

**Não rodou:** Windows. **Independência:** o código não depende de R1; o `code-index.md` tem as linhas de R1 e de R2 vizinhas
(conflito de uma linha de doc se R1 sair).

#### 12.6.3 Relato: R3, mapa dispositivo → `Profile`/`HostTranslateInfo` num cabeçalho puro (codador, 2026-11-14; `c3c77c7f`)

```text
Item: R3. Commits: `c3c77c7f` (1 commit, branch `refactor-lowering`). Relato: `architecture-plan.md` 12.6.3.
Harnesses: campos dumpados antes (`51133b6a`) e depois, com os dois arquivos de fatos: 77 do Profile, 77 do perfil de compute, 27 do HostTranslateInfo, 181 de 181 iguais em cada máquina; ir_suite [.host-facts],[shader-dump-env]: 3 casos / 65 asserções; impressão digital (RTX) igual (digest 30824a19…); braço AMD pela mesma ferramenta (`NATIVE_FP_FACTS`) antes e depois: igual (digest 6b2b1f94…, 1.738 módulos).
Mutações: 4 de 5 derrubadas por asserção do [.host-facts]: teste de driver de has_broken_fp16_float_controls; needs_demote_reorder sem o AMD proprietário; ballot reduction sem o teste de NVIDIA; separate_denorm_behavior comparando outro valor. Sobreviveu: required_guest_warp_size_stages sem o teste de subgroup_size_control (equivalente nos dispositivos replicados: no Vulkan 1.3 as propriedades só vêm com o recurso, então guest_warp_size_compute já é falso sem ele). Constante Vulkan errada no cabeçalho (Turnip 19): o msvc-check acusa pelo static_assert.
msvc-check: 9 file(s): 8 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s) (contra `51133b6a`, árvore com R1 a R3); --all-lines em vk_pipeline_cache.cpp e host_shader_caps.h: 2 checked, 0 finding(s).
Não compilou na nuvem: `vk_pipeline_cache.cpp`, `vk_pipeline_cache.h` (sintaxe pelo msvc-check); `gl_shader_cache.cpp` não foi tocado (not checked: glad).
Só o Windows confirma: que o log do cache ([BufferTexture] e o resto do construtor) sai igual ao do build anterior na RTX.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (o construtor roda uma vez; compute_profile, por pipeline de compute criado, como antes).
Lacunas locais decididas: constantes Vulkan como números no cabeçalho; DeviceCaps guardado no PipelineCache; o driver desconhecido no caso oculto.
Parei por: fim da entrega.
```

**O que mudou.** `video_core/host_shader_caps.h` (puro, sem Vulkan): `DeviceCaps` (um campo por getter, com o nome do getter no
comentário), `HostPolicies` (as duas políticas e o limite de compute, como parâmetro), `ProfileFromCaps`, `HostFromCaps` (com o
`ApplyDescriptorLimitPolicy`) e `ComputeProfileFromCaps`, com as regras de driver do construtor copiadas como estavam (o
inicializador designado na mesma ordem). Os valores Vulkan que as regras comparam (nove `VkDriverId`, seis estágios,
`INDEPENDENCE_ALL`, `Arch_Pascal`, `VK_MAKE_VERSION(512, 672, 0)`) são números no cabeçalho, conferidos por `static_assert` em
`vk_pipeline_cache.cpp`. O construtor preenche o membro `device_caps` e chama as funções; `CreateComputePipeline` chama
`ComputeProfileFromCaps(device_caps, profile, env.HasNativeRegisterCopies())`. **Nenhuma decisão de thread ou dono nova:** todos
os getters lidos são leituras simples do estado do `Device`, fixado na construção dele (verificado em `vulkan_device.h`, um a
um); `device_caps` é escrito no construtor e só lido depois, como `profile`.

**Getter → campo** (o preenchimento, um para um, para conferir contra o construtor antigo): `GetDriverID` → `driver_id`;
`GetDriverVersion` → `driver_version`; `IsNvidia` → `is_nvidia`; `GetNvidiaArch` → `nvidia_arch`; `SupportedSpirvVersion` →
`supported_spirv`; `IsDescriptorAliasingSupported` → `descriptor_aliasing`; `IsInt8Supported` → `int8`;
`IsUniformAndStorageBuffer8BitAccessSupported` → `uniform_and_storage_buffer_8bit`; `IsStorageBuffer8BitAccessSupported` →
`storage_buffer_8bit`; `IsShaderInt16Supported` → `int16`; `IsUniformAndStorageBuffer16BitAccessSupported` →
`uniform_and_storage_buffer_16bit`; `IsStorageBuffer16BitAccessSupported` → `storage_buffer_16bit`; `IsShaderInt64Supported` →
`int64`; `IsFloat64Supported` → `float64`; `IsFloat16Supported` → `float16`; `IsKhrShaderFloatControlsSupported` →
`float_controls`; `FloatControlProperties()`: `.denormBehaviorIndependence` → `denorm_behavior_independence`,
`.roundingModeIndependence` → `rounding_mode_independence`, os sete `VkBool32` (`shaderDenormPreserveFloat16/32`,
`shaderDenormFlushToZeroFloat16/32`, `shaderSignedZeroInfNanPreserveFloat16/32/64`) → os campos de mesmo nome, `!= VK_FALSE`
como antes; `IsKhrWorkgroupMemoryExplicitLayoutSupported` → `workgroup_memory_explicit_layout`; `IsWorkgroupMemoryExplicitLayout8BitAccessSupported`
→ `…_8bit`; `IsWorkgroupMemoryExplicitLayout16BitAccessSupported` → `…_16bit`; `IsKhrShaderQuadControlSupported` →
`shader_quad_control`; `IsSubgroupFeatureSupported(QUAD/VOTE/SHUFFLE_RELATIVE/ARITHMETIC)` → `subgroup_quad`, `subgroup_vote`,
`subgroup_shuffle_relative`, `subgroup_arithmetic`; `GetSubgroupSupportedStages` → `subgroup_supported_stages`;
`IsExtSubgroupSizeControlSupported` → `subgroup_size_control`; `IsGuestWarpSizeSupported(COMPUTE)` → `guest_warp_size_compute`;
`GetMaxSubgroupSize` → `max_subgroup_size`; `IsWarpSizePotentiallyBiggerThanGuest` → `warp_size_potentially_bigger`;
`IsExtShaderViewportIndexLayerSupported` → `shader_viewport_index_layer`; `IsNvViewportArray2Supported` → `nv_viewport_array2`;
`IsFormatlessImageLoadSupported` → `formatless_image_load`; `IsExtShaderDemoteToHelperInvocationSupported` →
`demote_to_helper_invocation`; `IsExtShaderAtomicInt64Supported` → `shader_atomic_int64`; `IsSharedInt64AtomicsSupported` →
`shared_int64_atomics`; `IsNvGeometryShaderPassthroughSupported` → `nv_geometry_shader_passthrough`;
`IsExtDepthClipControlSupported` → `depth_clip_control`; `MustEmulateScaledFormats` → `must_emulate_scaled_formats`;
`SupportsMultiViewport` → `multi_viewport`; `AreTransformFeedbackGeometryStreamsSupported` →
`transform_feedback_geometry_streams`; as quatro `Is…ArrayNonUniformIndexingSupported` → os quatro `…_nonuniform_indexing`;
`SupportsConditionalBarriers` → `conditional_barriers`; `HasNullDescriptor` → `null_descriptor`; `GetStorageBufferAlignment` →
`storage_buffer_alignment`; `GetMaxUserClipDistances` → `max_user_clip_distances`; os onze `GetMax…` de descritores → os onze
`max_…` de mesmo nome. Diferenças de forma, não de valor: o `GetNvidiaArch()` e o `GetDriverVersion()` passam a ser lidos sempre
(antes só depois de `IsNvidia()` e do teste de Qualcomm; são leituras de membro); o `static_assert` dos estágios de task e mesh
contra o Vulkan subiu para o topo do arquivo e o dos números de estágio foi para o cabeçalho.

**Caso oculto.** `ProfileFromFacts`, `HostFromFacts` e `ComputeProfile` ficaram como invólucros: `CapsFromFacts` preenche o
mesmo `DeviceCaps` pela réplica do dispositivo e elas chamam as funções do produto. **Continua réplica, declarada no comentário
`REPLICA`:** `ReplicaDevice` e `MeshLimitsFromFacts` (o código de `vulkan_device.cpp`). Decisões locais: o `VkDriverId` vira
número só para os nove drivers que o cabeçalho nomeia, outro falha dizendo o nome (antes um driver desconhecido passava por
comparação de texto; os dois arquivos de fatos são NVIDIA e AMD); a recusa antiga de Qualcomm (teste de versão não replicado)
saiu, porque a versão vem do arquivo de fatos e o teste é o do produto; `nvidia_arch` é Ampere (5) ou Turing (4) conforme a
réplica detecta, e Ampere fora da NVIDIA, que é o valor inicial do membro.

**Não rodou:** Windows; o caso `[.host-facts]` na base (o dump campo a campo cobre a mesma pergunta); OpenGL não foi tocado.

#### 12.6.4 Relato: R4, canal único de degradação da tradução (codador, 2026-11-14; `440e7035..39afbb30` e o commit deste relato)

```text
Item: R4. Commits: `440e7035`, `bb8a6c7a`, `bfe98c22`, `39afbb30` e o deste relato (5 commits, branch `refactor-lowering`). Relato: `architecture-plan.md` 12.6.4.
Harnesses: ir_suite [degradations] (`shader_degradations.cpp`, backend ligado): 24 casos / 2.852 asserções; no commit `bb8a6c7a` sozinho (árvore própria, objetos do zero): build verde, 4 casos / 320 asserções; "Mesh outputs without an emission target*",[storage-untracked],[undefined-values]: 3 casos / 61 asserções; `native_shader.cpp` caso a caso (backend ligado) em `bcb6863c` e na entrega: 475 casos, os mesmos 473 passam e os mesmos 2 dão SIGSEGV (código não ligado, nos dois); impressão digital: `check` OK no estado de `bfe98c22` (digest 30824a19…, módulos e linhas iguais), `check-modules` OK com o relatório novo (1.766 módulos idênticos de 1.899 programas; prefixo antigo das 1.766 linhas idêntico byte a byte), arquivo regenerado em `39afbb30` (digest 79a296fc…, só a coluna do relatório mudou); test_fingerprint.py 6 testes; test_perf_report.py 26 testes; code-index --check 0 problemas.
Mutações: 42 de 42 derrubadas por asserção (41 no [degradations]: um registro tirado por entrada alcançável, a troca W/outro do centroide, `writes_device_memory` sem a memória global, o `switch` dos espelhos, `DegradationSaidFor`, a ordem da pior gravidade, o `Join`; 1 no caso de mesh); test_fingerprint.py: 2 de 2.
msvc-check: 27 file(s): 26 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s) (contra `bcb6863c`).
Não compilou na nuvem: `shader_cache.cpp`, `shader_cache.h`, `vk_pipeline_cache.cpp` (sintaxe pelo msvc-check), `gl_shader_cache.cpp` (not checked: glad).
Só o Windows confirma: o build; que o log de uma partida traz a linha nova (texto abaixo) e a linha S15-D40 como antes, e que nenhum aviso por instrução do backend sobrou.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (um incremento dentro de cada ramo que degrada, na tradução; um laço de 43 entradas por programa na criação do pipeline).
Lacunas locais decididas: campos soltos espelhados; três gravidades; um orçamento de log por gravidade pior; a chamada depois da emissão; o relatório depois da emissão; as linhas do H3 e do centroide absorvidas; o `Join` do VertexB.
Parei por: fim da entrega, com uma parte parada: o frontend Maxwell (abaixo).
```

**O que mudou, por commit.** `440e7035` (ferramenta): `fingerprint.sh check-modules` compara só a coluna dos módulos (e os
totais do caso, e o STALE), com o teste `test_fingerprint.py`. `bb8a6c7a` (`[EMULATOR CODE]`): `shader_recompiler/degradation.h`
(lista `SHADER_DEGRADATIONS` e contadores `Degradations`), o membro `Shader::Info::degradations`, `DegradationCount`,
`WorstDegradation` e `DegradationList` em `shader_info.h`; `VideoCommon::NoteProgramDegradations(info, hash, native)` no lugar de
`NoteUntrackedGlobalAccesses` e `NoteUndefinedValues`, chamada uma vez por programa **depois da emissão** nos dois caches (gráfico
e compute). `bfe98c22` (`[EMULATOR CODE]`): cada caminho registra a sua entrada (backend por `EmitContext::Degrade`, passes por
`program.info.degradations.Record`), os avisos por instrução saem, a fusão VertexA+B soma as entradas do VertexB; um caso por
entrada. `39afbb30` (teste e arquivo gerado): a linha do `EDEN_NATIVE_INFO_REPORT` é escrita depois da emissão e acrescenta as
entradas não espelhadas, `nome=contagem`, depois dos campos de antes; `docs/dumps/translation.fingerprint` regenerado, sem
`TRANSLATION_REVISION` novo (revisão 7, Vulkan 46).

**Gravidade (decisão local).** `image`: a imagem pode sair errada (valor descartado, lido como zero ou de outro lugar, escrita ou
instrução pulada, memória compartilhada sem a ordem do convidado). `precision`: só valores especiais (denormais, zero com sinal,
NaN, infinito), a posição de amostragem dentro do pixel ou a largura de um tipo aritmético. `informational`: fato do programa que
não é defeito sozinho (guarda que só age passado um limite, valor sem escrita em algum caminho). A linha sai em Warning quando a
pior entrada é `image` e em Info nas outras duas (Info e não Debug, para o H3 continuar visível como S16.18 decidiu).

**Campos soltos (decisão local): ficaram campos, com entrada espelhada.** `DegradationCount` lê o campo; ninguém registra a
entrada espelhada (o caso de lista confere). É o diff menor: os escritores dos seis campos, os casos `[storage-untracked]`,
`[undefined-values]` e os de 7.9.46, a linha S15-D40 que o `perf_report.py` lê e o prefixo do relatório do caso oculto ficam como
estavam.

**As entradas, onde são registradas e o teste** (`shader_degradations.cpp`, salvo dito; "sim" = caso com controle em zero e
mutação derrubada):

| Entrada | Grav. | Onde | Teste |
| --- | --- | --- | --- |
| `untracked_global_access`, `untracked_global_no_low_address` | image | espelhos de `Info::untracked_global_accesses` e `untracked_global_no_low_address` (passe de storage) | `[storage-untracked]` (existente) |
| `storage_candidate_dropped`, `undeclared_dynamic_pointer_leaf` | image | espelhos de `storage_candidates_dropped` e `undeclared_dynamic_pointer_leaves` (7.9.46) | casos de 7.9.46 (existentes) |
| `undefined_u32`, `undefined_u1` | informational | espelhos de `undefined_u32_values`, `undefined_u1_values` (H3); ditos só para programa nativo, como antes | `[undefined-values]` (existente) |
| `storage_tracked_without_bias` | informational | `CollectStorageBuffers`, rastreio sem o viés NVN (era `LOG_DEBUG` por acesso) | sim |
| `conditional_barrier_removed` | image | `ConditionalBarrierPass` (era `LOG_WARNING` por barreira) | sim |
| `texture_array_capped` | image | `TexturePass`, array dinâmico cortado ao teto do host (M-4) | sim |
| `dynamic_texture_index_clamped` | informational | `TexturePass`, `UMin` no índice dinâmico (S13.43 item 1) | sim |
| `fp64_lowered_to_fp32`, `fp16_lowered_to_fp32`, `int64_lowered_to_int32` | precision | os três passes de rebaixamento, por instrução cujo opcode o passe mudou | sim |
| `mesh_header_line_without_output` | informational | `SetMeshInfo` (era `LOG_WARNING` por programa; a linha do Vulkan das aproximações de mesh continua dizendo o número) | caso de mesh de `native_shader.cpp` |
| `loop_safety_guard` | informational | `Traverse`, nó `Repeat` com a guarda (H1) | sim |
| `signed_zero_inf_nan_not_preserved` | precision | `SetupSignedNanCapabilities`, saída cedo por fp16 quebrado (M-1) | sim |
| `fp16_denorm_mode_skipped` | precision | `SetupDenormControl`, modo fp16 não declarado (sem comportamento separado ou fp16 quebrado) | sim |
| `fp32_denorm_flush_and_preserve`, `fp32_denorm_preserve_unsupported`, `fp16_denorm_flush_and_preserve`, `fp16_denorm_preserve_unsupported` | precision | `SetupDenormControl` (eram os quatro `LOG_DEBUG`; M-12) | sim |
| `centroid_position_w_at_center`, `centroid_builtin_at_center` | precision | `EmitGetAttribute` (eram contadores do contexto e o aviso por módulo `NoteCentroidBuiltinLoads`, que saiu) | sim |
| `single_lane_subgroup_form` | image | `StageSupportsSubgroups`, estágio sem subgrupos que não é recusado (M-2: fragmento, vértice…) | sim |
| `barrier_without_device_memory` | image | `EmitBarrier` em programa que escreve SSBO, imagem ou memória global (M-3) | sim |
| `texture_offset_dropped`, `gather_offsets_ignored` | image | `ImageOperands::AddOffset` (calado) e o construtor do PTP (aviso) (M-7) | sim |
| `implicit_lod_bias_dropped` | image | `EmitImageSampleImplicitLod` e `…DrefImplicitLod` fora do fragmento (M-8) | sim (o ramo implícito) |
| `indexed_attribute_access` | informational | `DefineAttributeMemAccess`, funções indexadas de leitura e de escrita (M-9) | sim (a leitura) |
| `global_memory_without_int64` | image | 8 sítios em `emit_spirv_memory.cpp`, 2 em `emit_spirv_atomic.cpp` | sim (`LoadGlobal32`, `WriteGlobal32`) |
| `atomic_without_descriptor_aliasing`, `atomic64_not_atomic` | image | `StorageAtomicU64`, `StorageAtomicU32x2` e quatro atômicos de 64 bits | sim (`StorageAtomicU64`) |
| `typeless_image_read_null` | image | `EmitImageRead` | sim |
| `non_uniform_decoration_omitted` | image | `MarkNonUniform`, índice dinâmico sem o recurso (calado) | sim |
| `demote_as_kill` | image | `EmitDemoteToHelperInvocation` sem demote (calado) | sim |
| `clip_distance_store_dropped`, `layer_store_dropped`, `viewport_index_store_dropped`, `viewport_mask_store_dropped` | image | `OutputAttrPointer` (dois avisos, três sítios calados) | sim (os dois sítios do viewport) |
| `geometry_passthrough_unsupported`, `geometry_stream_not_immediate` | image | `DefineEntryPoint`; `EmitEmitVertex` e `EmitEndPrimitive` | sim (`EmitVertex`) |
| `system_value_stubbed` | image | `EmitInvocationInfo` fora de tesselação e geometria, `EmitSR_WScaleFactorXY/Z` | sim |
| `unknown_case` | image | `CasFunction`, o `default:` do `switch` de `Operation` | **não**: inalcançável (o `switch` nomeia as cinco operações do enum local) |

43 entradas, 6 espelhadas. Exaustiva e consistente por `static_assert` (ordem do enum, nome `lower_snake_case` único, descrição
não vazia) e pelo caso de lista. Sítios sem mutação própria (a entrada tem outro sítio mutado): os outros 9 de
`global_memory_without_int64`, os outros 5 de `atomic64_not_atomic` e 1 de aliasing, o dref de `implicit_lod_bias_dropped`, a
escrita de `indexed_attribute_access`, `EmitEndPrimitive`.

**Avisos soltos de `backend/spirv/*` e `ir_opt/*`:** 36 pelo `grep` (o levantamento dizia 35); 33 viraram entradas. Ficaram os três
`LOG_INFO` de `texture_pass.cpp` (`[BufferTexture]`): um é o resumo por programa das formas de handle (não é degradação), os dois
outros precedem a recusa (`throw`) da junção VertexA+B.

**`default:` calados nesses arquivos.** Conferidos um a um. No backend, só o de `CasFunction` é `default` de `switch` exaustivo que
seguiria com resultado inválido (agora conta `unknown_case`); os outros escolhem por estágio (`DefineInput`, `AttrPointer`,
`EmitGetAttributeIndexed`, `DefineOutputs`), dão a identidade a `InputGenericLoadOp::None`, caem no deslocamento em execução
(`AddOffset`) ou não precisam do ajuste (`ImageGatherSubpixelOffset`); o de `EmitInvocationInfo` virou `system_value_stubbed`. Em
`ir_opt`, todo `default: break` é filtro de opcode, não degradação.

**Os que eu tornaria recusa (para o planejador; nenhum mudou; todos dão zero no zip com a RTX):** `unknown_case` (`CasFunction`
devolveria um `Id` vazio: `LogicError`); `atomic_without_descriptor_aliasing` (devolve zero sem escrever);
`global_memory_without_int64` (leitura zero, escrita perdida); `typeless_image_read_null`; `gather_offsets_ignored` (S16.16 já
sugeria); `system_value_stubbed` de `InvocationInfo` fora de tesselação e geometria.

**Parei: o frontend Maxwell (registrar pede estado que o lugar não tem).** O `TranslatorVisitor` (`frontend/maxwell/translate/impl`)
e `structured_control_flow.cpp` só têm o `Environment` e o bloco; o `Program` e a `Info` não chegam lá (`BuildASL` →
`TranslatePass` → `Translate(env, block, …)`). Seria um carregador novo (parâmetro em `BuildASL`, `Translate` e no visitante, ou
um registro por thread) para 11 sítios, todos com o aviso de antes: `move_register.cpp:21` (MOV com máscara, M-10), `vote.cpp:50`
(`VOTE` em vértice, tesselação ou geometria, M-10), `load_store_local_shared.cpp:158` (escrita local descartada),
`move_special_register.cpp:141`, `:144`, `:161`, `:164` (SR stubs), `floating_point_swizzled_add.cpp:22`, `not_implemented.cpp:203`
e `:215` (RAM, SAM), `structured_control_flow.cpp:932` (demotes com mais de um retorno); fora da contagem, `frontend/ir/ir_emitter.cpp:267`
(FCSM_TR) e `frontend/ampere/ops_float.cpp:149` (frontend Ampere, fora do modo padrão). O único sítio do frontend com o programa
(`translate_program.cpp`, linhas de mesh) foi convertido. Decisão pedida: o carregador (linhas lidas em `bcb6863c`).

**Medida: programas por entrada, por título** (caso oculto sobre o zip inteiro, fatos da RTX 5060 Ti 610.88, uma passada; a
tradução é determinística). 1.766 programas traduzidos e emitidos: Ocarina `0400486024dec000` 1.094 (cs 132, fs 507, vs 427, ms 26,
ts 2), Fire Emblem `04007ef01f8ae000` 662 (cs 50, fs 326, vs 286), outros 10 (`040077201be50000` 6 cs, `0400d4201c6ea000` 4 cs).
Só as entradas com algum programa:

| Entrada | Ocarina | FE | outros | ocorrências | estágios (programas) |
| --- | --- | --- | --- | --- | --- |
| `undefined_u32` | 656 | 351 | 4 | 7.332 | fs 508, vs 354, cs 124, ms 24, ts 1 |
| `undefined_u1` | 446 | 242 | 3 | 1.988 | fs 337, vs 227, cs 103, ms 23, ts 1 |
| `undeclared_dynamic_pointer_leaf` | 5 | 3 | 0 | 26 | cs 6, fs 2 |
| `dynamic_texture_index_clamped` | 95 | 79 | 0 | 2.046 | fs 173, cs 1 |
| `fp16_lowered_to_fp32` | 340 | 12 | 2 | 823.759 | fs 303, cs 51 |
| `loop_safety_guard` | 344 | 126 | 3 | 761 | fs 396, cs 52, vs 24, ts 1 |
| `fp32_denorm_flush_and_preserve` | 582 | 366 | 3 | 951 | fs 486, vs 357, cs 100, ms 8 |
| `fp32_denorm_preserve_unsupported` | 1 | 9 | 0 | 10 | cs 10 |
| `centroid_position_w_at_center` | 114 | 0 | 0 | 351 | fs 114 |
| `barrier_without_device_memory` | 27 | 15 | 6 | 557 | cs 48 |
| `indexed_attribute_access` | 1 | 0 | 0 | 1 | fs 1 |

Zero em todos os títulos: os outros 32 (os espelhos de acesso não rastreado e de candidato cortado, `storage_tracked_without_bias`,
`conditional_barrier_removed`, `texture_array_capped`, os rebaixamentos fp64 e int64, as linhas de mesh, M-1, o modo fp16, os dois de
fp16 denormal, `centroid_builtin_at_center`, M-2, M-7, M-8 e todas as de host sem recurso).

**O que chama atenção (sem ação):**
1. **`fp16_lowered_to_fp32`: 354 programas, 823.759 instruções.** Na RTX o tradutor não usa fp16: `vulkan_device.cpp` desliga
   `shaderFloat16` na NVIDIA Ampere e mais nova ("Ampere and newer have broken float16 math"), e a réplica do caso oculto faz o
   mesmo. Todo fp16 do Ocarina vira fp32 (um compute sozinho, `04e590f4ebe8b638_cs`, tem 46.184 instruções rebaixadas).
   Consequência: **M-1 dá zero na máquina do usuário**, porque depois do rebaixamento o programa não tem fp16; a leitura de S16.16
   ("vale para todo programa nativo com fp16 na NVIDIA") não ocorre com este perfil.
2. **M-12 em 951 de 1.766 programas** sem modo de denormal fp32 declarado; na RTX nem flush nem preserve fp32 existem
   (`shaderDenormFlushToZeroFloat32` e `shaderDenormPreserveFloat32` falsos nos fatos), então ali o efeito é nenhum.
3. **M-3 em 48 computes de todos os títulos** (Kirby e Mario Tennis inclusive), 557 barreiras; S16.19 media 31 (o zip cresceu).
4. **Centroide de `PositionW` no centro em 114 fragmentos do Ocarina** (351 leituras; S16.19 via 32 com o aviso antigo).
5. **O FE toma os mesmos caminhos do Ocarina** (H1 em 126 programas, `UMin` de textura em 79 fragmentos, M-3 em 15 computes): não
   tinha números em S16.19.
6. Nenhuma entrada de host sem recurso dispara na RTX, como esperado; a medida com os fatos da AMD não foi feita.

**Texto exato da linha nova** (classe `Shader`; Warning quando a pior é `image`, Info nas outras; um `LogBudget` por gravidade
pior: os 8 primeiros programas de cada uma por partida e depois potências de dois):

```text
Shader program {:016x} degrades in translation, worst {image|precision|informational}: name=count name=count ... (programs whose worst is {same severity} in this game: {n}; in the process: {p})
```

Exemplo, com os números do zip para o compute nativo `04e590f4ebe8b638`: `Shader program 04e590f4ebe8b638 degrades in translation,
worst image: undefined_u32=4 undefined_u1=7 fp16_lowered_to_fp32=46184 loop_safety_guard=1 fp32_denorm_flush_and_preserve=1
barrier_without_device_memory=5 (programs whose worst is image in this game: 1; in the process: 1)`. A linha S15-D40 (`Storage
buffer failed to track for …`) continua igual, com o seu orçamento, antes da nova.

**Outras decisões locais.** (1) A chamada vai depois da emissão; um programa recusado entre tradução e emissão (mesh sem a
extensão, "known issues" fora da NVIDIA, geometria nativa sem geometry shader) deixa de ter as linhas, e essas recusas têm a sua;
o estágio de geometria emulado (hash 0) não é dito, como antes. (2) Um orçamento e uma contagem por gravidade pior, para que os
`image` não fiquem atrás dos muitos `precision`. (3) Saíram a linha do H3 (`has values with no write on some path`) e o aviso de
centroide por módulo: as contagens estão na linha nova; nenhuma ferramenta lia os dois textos (`grep` em `tools`). (4)
`MergeDualVertexPrograms` soma as entradas do VertexB (`Degradations::Join`); os campos espelhados mantêm a junção que tinham (o
achado de S16.17 sobre os não rastreados do VertexB continua aberto). (5) `DegradationList` e `WorstDegradation` ficaram puros em
`shader_info.h`, para o texto da linha ser testado na nuvem (`shader_cache.cpp` não compila aqui).

**Procure antes de construir.** Reaproveitados: `common/log_budget.h`, o modelo de contagem na `Info` com aviso no cache (S15-D40,
S16.17), o caso oculto e o `EDEN_NATIVE_INFO_REPORT` (S16.18), o `ir_suite.sh` com o backend do `native-mesh-harness`, o
`EmptyEnvironment`, o caso de mesh existente. A impressão digital não comparava só módulos: ganhou o modo, no próprio
`fingerprint.py`, em commit próprio, com teste.

**Não rodou:** Windows; o braço AMD da medida (`NATIVE_FP_FACTS`); `policy-harness` (nenhuma política tocada).

#### 12.6.5 Relato: R4, delta do frontend Maxwell, pelo carregador explícito (codador, 2026-11-14; `a301ba63..8c037463` e o commit deste relato)

Decisão do planejador sobre a parada de 12.6.4 (o parágrafo de lá fica como histórico): parâmetro explícito, sem registro por
thread e nada no `Environment`; nenhuma recusa neste bloco (`unknown_case` vai para R12).

```text
Item: R4, delta do frontend. Commits: `a301ba63`, `224b1b64`, `8c037463` e o deste relato (4 commits, branch `refactor-lowering`, sobre `4d2b2304`). Relato: `architecture-plan.md` 12.6.5.
Harnesses: ir_suite [degradations] (backend ligado): 33 casos / 4.584 asserções; `native_shader.cpp` caso a caso (backend ligado) em `bcb6863c` e em `224b1b64`: 475 casos, os mesmos 473 passam e os mesmos 2 dão SIGSEGV (também em `a301ba63`); `native-s7-probe` compila e liga; impressão digital: `check-modules` OK antes de cada regravação (1.766 módulos idênticos de 1.899 programas), arquivo regenerado em `8c037463` (digest 1c938d85…, 0 diferenças na coluna dos módulos), `check` OK; code-index --check 0 problemas.
Mutações: 14 de 14 derrubadas por asserção (cada registro novo tirado: MOV com máscara, VOTE_vtg, STL, afinidade, registrador desconhecido, FSWZADD, RAM, SAM, combinação de demotes, FCSM_TR em CSET, em CSETP e no desvio; `Translate` e `TranslateProgram` passando um `Degradations` local).
msvc-check: 17 file(s): 17 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (contra `4d2b2304`).
Não compilou na nuvem: nenhum (frontend e testes compilam no ir_suite).
Só o Windows confirma: o build (assinaturas de `BuildASL`, `Translate` e do `TranslatorVisitor`).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado (um incremento dentro do ramo que degrada, na tradução; uma comparação do teste de fluxo em CSET, CSETP e por condição de desvio).
Lacunas locais decididas: nomes e gravidades das entradas; os dois SR_WSCALEFACTOR sem entrada no frontend; o FCSM_TR registrado nos três chamadores; `VisitExpr` recebe o `Degradations`.
Parei por: fim da entrega.
```

**O carregador.** `BuildASL(..., Degradations&)` → `TranslatePass` (referência membro) → `Maxwell::Translate(env, block, begin, end,
degradations)` → `TranslatorVisitor` (membro `Degradations& degradations` e `Degrade(Degradation, u32 = 1)`, a forma de
`EmitContext::Degrade`). `TranslateProgram` passa `program.info.degradations`. Os outros chamadores (os 52 `TranslatorVisitor` de
`native_shader.cpp`, as 3 de `tools/native-s7-probe/s7_probe.cpp`, o `BuildASL` do caso de mesh e os casos novos) passam um local.
`Ampere::Translate` não mudou: `ops_float.cpp:149` (frontend Ampere, fora do modo padrão) continua com o `LOG_INFO` (não convertido).
Nenhum dono, thread ou lifetime novo: o `Degradations` é da `Info` do programa, que vive durante toda a tradução, na thread que traduz.

**Entradas novas (9; todas no grupo "Maxwell frontend" de `degradation.h`):**

| Entrada | Grav. | Sítio (antes: o aviso) | Teste |
| --- | --- | --- | --- |
| `masked_move_skipped` | image | `move_register.cpp`, `MOV` (M-10; MOV_reg, MOV_cbuf, MOV_imm, MOV32I) | sim (reg e MOV32I; controles 0xf e 0x1) |
| `vote_vtg_skipped` | image | `vote.cpp`, `VOTE_vtg` (M-10) | sim (controle: `VOTE`) |
| `local_store_out_of_bounds_dropped` | image | `load_store_local_shared.cpp`, `STL` com deslocamento imediato além do tamanho local | sim |
| `special_register_affinity_zero` | informational | `move_special_register.cpp`, `SR_AFFINITY` (o valor padrão do hardware) | sim |
| `special_register_unknown_zero` | image | `move_special_register.cpp`, `default:` (era `LOG_CRITICAL`) | sim (controle: `SR_TID`) |
| `swizzled_add_ndv_ignored` | image | `floating_point_swizzled_add.cpp`, NDV | sim |
| `active_mask_instruction_skipped` | image | `not_implemented.cpp`, `RAM` e `SAM` (mesmo efeito, uma entrada) | sim (os dois) |
| `flow_test_fcsm_tr_false` | image | `condition_code_set.cpp` (`CSET`, `CSETP`) e `structured_control_flow.cpp` (`VisitExpr`, condição de desvio); o aviso de `ir_emitter.cpp` (`GetFlowTest`) saiu, o valor continua falso | sim (os três, com controle `T`) |
| `demote_combination_skipped` | image | `structured_control_flow.cpp`, `DemoteCombinationPass` com mais de um retorno (era `LOG_DEBUG`) | sim (via `BuildASL`, os quatro braços: um ou dois retornos, host com ou sem a reordenação) |

Mais um caso do carregador inteiro: um compute com MOV mascarado por `TranslateProgram` chega a `program.info` com a contagem 1.

**Decisões locais.** (1) **`SR_WSCALEFACTOR_XY/Z` (os outros dois stubs de `move_special_register.cpp`) perderam o aviso sem entrada
no frontend:** o backend SPIR-V já registra `system_value_stubbed` quando emite a constante deles (12.6.4); registrar também no
frontend contaria cada leitura duas vezes (e a do frontend contaria leituras que a eliminação de código morto tira). Nos backends
GLSL e GLASM, que não registram, essas leituras ficam sem contagem. (2) **FCSM_TR:** o pedido dizia registrar no visitante se ele
soubesse; os três chamadores de `GetFlowTest` sabem (dois no visitante, um no `TranslatePass`), então o aviso do emissor saiu.
`VisitExpr` (função livre, recursiva) ganhou o parâmetro. (3) `Read` de `move_special_register.cpp` (função livre) também.
(4) `ISBERD` (`internal_stage_buffer_entry_read.cpp`) mantém o `LOG_DEBUG` de traço: não é degradação.

**Medida: programas por entrada nova, por título** (caso oculto sobre o zip inteiro, fatos da RTX 5060 Ti 610.88, 1.766 programas:
Ocarina 1.094, FE 662, outros 10): **as nove entradas dão zero em todos os títulos.** MOV com máscara e VOTE de vértice/geometria (M-10)
não aparecem nem no Ocarina nem no FE; nenhuma escrita local é descartada. Uma passada extra com os fatos da AMD (RX 9070 XT
2.0.416, `NATIVE_FP_FACTS`, arquivo fora do repositório e apagado), porque `demote_combination_skipped` só age com
`needs_demote_reorder`, que a RTX não tem:

| Entrada (AMD) | Ocarina | FE | outros | ocorrências | estágios |
| --- | --- | --- | --- | --- | --- |
| `demote_combination_skipped` | 109 | 74 | 0 | 183 | fs 183 |

As outras oito dão zero também na AMD (medido no estado de `a301ba63`; FCSM_TR foi medido só com a RTX). **Chama atenção:** na AMD,
183 fragmentos (109 do Ocarina, 74 do FE) têm demote e mais de um retorno, e a reordenação de demote que o host pede não é feita
neles. Sem ação.

**Não rodou:** Windows; FCSM_TR com os fatos da AMD; `policy-harness` (nada tocado).

#### 12.6.5a Leitura do planejador sobre R4 e o complemento (2026-11-14; `440e7035..9ade269c`)

- **Conferido pelo planejador (verificado, comandos rodados por ele):** a coluna de módulos de
  `docs/dumps/translation.fingerprint` é idêntica à de `bcb6863c` em `4d2b2304` e em `9ade269c` (1.899 linhas, `cmp`); e
  `fingerprint.sh check` dá OK nas duas pontas (digests `79a296fc` e `1c938d85`, revisão 7, cache do Vulkan 46). A tradução
  não mudou em R4. Lido no diff: `degradation.h`, `shader_info.h`, a fiação em `shader_cache.cpp` e nos dois caches de
  pipeline, o carregador do frontend e uma amostra dos sítios do backend. Contagens de casos e de mutações: do relato, não
  repetidas.
- **Decisões:** o carregador do frontend é parâmetro explícito (12.6.5), sem registro por thread e sem nada no
  `Environment` (a tradução roda em threads de trabalho; o `Environment` é entrada do jogo e é o que o cache em disco guarda).
  Nenhuma das seis entradas que o codador tornaria recusa muda neste bloco: `unknown_case` vai para o R12; as outras cinco
  ficam como entradas (todas dão zero na RTX), e virar recusa é decisão de quando um host as disparar, com o jogo na mão.
- **Aceito como está:** a chamada depois da emissão (o programa recusado entre tradução e emissão perde as linhas, e a recusa
  tem a sua); os avisos de `SR_WSCALEFACTOR` sem entrada de frontend (o backend SPIR-V já conta; GLSL e GLASM ficam sem
  contagem, dito); o `Ampere::Translate` sem o parâmetro (frontend fora do modo padrão).
- **Achados da medida que viram nota, não item:** `fp16_lowered_to_fp32` em 354 programas porque a RTX fica sem `shaderFloat16`
  (`vulkan_device.cpp`, igual na referência), logo M-1 de S16.16 não ocorre na máquina do usuário; `demote_combination_skipped`
  em 183 fragmentos com os fatos da AMD (109 do Ocarina, 74 do Fire Emblem) e zero na RTX: fica para quando houver rodada em
  AMD. As nove entradas do frontend dão zero em todos os títulos do zip, M-10 inclusive.
- **Sem revisão do papel revisor** (entra em `docs/inbox/reviewer.md` ao integrar no `dev`).

#### 12.6.6 Desenho fechado: R5, sinais de saúde no ramo de falha e o relatório de saúde da partida (planejador, 2026-11-14; código lido em `66af9008` e, para R4, em `4d2b2304`)

Classe: localizada, com desenho curto porque toca caminhos comuns (cache de buffers, cache de texturas, rasterizador). Sem
mudança de contrato, dono nem thread: só contadores atômicos em ramos que hoje já devolvem nulo, cortam ou recusam.

**Problema (verificado).** Os sinais de saúde existem, mas espalhados e cada um do seu jeito: `tools/perf-report` precisa de
44 expressões regulares sobre linhas de aviso raleadas e sobre as linhas de taxa de `EDEN_BACK_THREAD_STATS` (tabela `HEALTH`
de `perf_report.py`); metade só existe com as estatísticas ligadas; e três ramos seguem calados: o ramo NVN de
`BufferCache::StorageBufferBinding` (endereço alinhado não mapeado ou tamanho zero: `LOG_DEBUG` e `NULL_BINDING`; sem palavra de
tamanho plausível, `min(mapeado, 8 MiB)` sem dizer que cortou, `storage_buffer_size.h`, `StorageBufferSize`), a entrada
inválida de `TextureCache::VisitImageView` (`IsValidEntry` falso: vista nula sem log) e o `FindOrInsertImage` sem sucesso de
`CreateImageView`. São M-5 e M-6 de `native-shader-gaps.md` S16.16. O R4 já conta o que a tradução cede, por programa; falta
somar por partida.

**Mecanismo.**

1. **`src/video_core/health.h`, puro (só atômicos, como `common/log_budget.h`).**
   - Lista única `VIDEO_HEALTH_SIGNS(X)`: `X(id, grupo, nome, pesa, descrição)`. Grupos: `storage`, `textures`, `rejections`.
     `pesa` diz se o sinal conta para a linha de resumo (um endereço zero numa entrada de textura é normal e não pesa).
     `static_assert` de consistência no molde de `degradation.h` (nome único em `lower_snake_case`, descrição, ordem do enum).
   - `NoteHealth(HealthSign, u64 n = 1)` devolve o total da partida depois da soma (`fetch_add` relaxado). **Regra escrita no
     cabeçalho:** só se chama dentro de um ramo que já falha (devolve nulo, corta, pula, recusa). O caminho saudável não
     ganha instrução.
   - Tradução: dois vetores atômicos por entrada de `Shader::DEGRADATIONS` (programas com a entrada, ocorrências) e um
     `HealthProgramLedger` (mutex e conjunto de hashes) para que um programa conte uma vez por partida mesmo estando em vários
     pipelines. `NoteProgramHealth(const Shader::Info&, u64 unique_hash, bool native)` soma só na primeira vez do hash e
     respeita `DegradationSaidFor`.
   - `BeginHealthSession()` zera tudo. `HealthSnapshot TakeHealthSnapshot()`; `std::vector<std::string> FormatHealth(const
     HealthSnapshot&)` puro, que é o texto do bloco.
2. **Texto do bloco** (estável; `perf-report` passa a lê-lo). Classe `HW_GPU`, nível Info, sem orçamento (uma vez por partida):

   ```text
   [Health] session summary: signs that weigh and are not zero: N (storage a, textures b, rejections c, translation image d)
   [Health] translation: programs said P; image: nome=programas/ocorrências ...; precision: ...; informational: ...
   [Health] storage: nome=contagem ...
   [Health] textures: nome=contagem ...
   [Health] rejections: nome=contagem ...
   ```

   Grupo sem sinal diferente de zero imprime `none`. Em `translation`, só as entradas de gravidade `image` pesam no resumo.
   Partida saudável: `N` igual a 0 e quatro linhas `none` (ou só `precision`/`informational` na tradução).
3. **Onde começa e onde imprime.** `BeginHealthSession()` dentro de `BackStats::BeginSession()` (`back_thread_stats.cpp`),
   ao lado de `Common::BeginLogSession()`: é o gancho que o `System` já chama antes de existir qualquer produtor da partida.
   `ReportHealth()` em `System::ShutdownMainProcess` (`core.cpp`), ao lado de `ListDiag::EndSession()`: os produtores já
   foram unidos, o bloco é exato. Não há relatório periódico nesta forma: os avisos com orçamento de cada sítio continuam
   como estão, e são o que sobra se a partida não fechar pelo menu (dito no cabeçalho como limite).
4. **Sinais ligados neste bloco (cada um num ramo de falha existente):**
   - `storage`: os seis motivos de `NativeStorageNull` (em `ApplyNativeStorageEffects`, onde hoje somam em
     `native_storage_null`); o corte do binding nativo ("clipped so far"); o uniforme não mapeado ligado como nulo;
     **novos, M-5:** `nvn_null_unmapped`, `nvn_null_size_zero` (o `LOG_DEBUG` vira aviso com `LogBudget`, com o índice do
     cbuf e o total) e `nvn_no_size_word` e `nvn_clipped_at_ceiling` (este só quando o mapeado passa dos 8 MiB).
     Para o caminho saudável do NVN não ganhar instrução, `StorageBufferSize` vira um molde que recebe um chamável invocado
     **só no ramo de queda** (`return (std::min)(mapped_size, 8 MiB)`); a forma de três argumentos de hoje continua e passa um
     chamável vazio. Diferencial no teste: as duas formas dão o mesmo tamanho numa varredura.
   - `textures`: índice de vista e de sampler além do pool (junto do `budget.Next()` que já existe); **novos, M-6:**
     `view_null_address_zero` (não pesa, sem aviso), `view_null_address_out_of_range`, `view_null_unmapped` e
     `view_null_no_image` (os três pesam; aviso com `LogBudget` nos dois últimos, com o endereço). `IsValidEntry` continua
     como está no caminho saudável: o motivo é classificado **depois** de ele devolver falso, por uma função pura nova em
     cabeçalho próprio da área (o codador escolhe o lugar e diz).
   - `rejections`: draws e dispatches recusados por motivo (sem pipeline, configuração, limite de grade), **nos sítios de
     `vk_rasterizer.cpp` que chamam `note_outcome` com um evento de recusa**, não dentro do lambda comum (ele roda em todo
     draw, e o caminho saudável não ganha instrução). `video_core/work_outcomes.h` já separa o draw pulado pela compilação
     em segundo plano (`DrawTranslating`, `DrawNotBuilt`), que não é recusa e não entra. A recusa por exceção entra só se
     houver um ramo de captura sempre ativo onde somar (hoje ela é deduzida num `SCOPE_EXIT` que depende das estatísticas
     ligadas); se não houver, fica fora e o relato diz. **Em commit próprio**, o último do código.
   - `translation`: `NoteProgramHealth` chamado por `NoteProgramDegradations` (`shader_cache.cpp`). **No mesmo bloco, em
     commit próprio:** a entrada `barrier_without_device_memory` desce de `image` para `informational`, com o motivo na
     descrição. A referência emite a mesma barreira para todo programa do zip (ela só marca memória coerente em duas formas
     de instrução que aqui são recusa, e nenhuma ocorre nos 3.202 binários nativos do zip: `native-shader-gaps.md` S16.41, no
     `dev`); com gravidade de imagem a entrada marcaria toda partida do Ocarina e do Fire Emblem para sempre.
5. **`tools/perf-report`:** uma entrada nova que lê o bloco `[Health]` quando o log o tem e o imprime nas linhas `health`;
   os sinais antigos continuam para logs anteriores. Teste em `test_perf_report.py`.

**O que não muda.** Nenhum binding, nenhuma vista, nenhuma recusa e nenhum texto de aviso existente (as 44 expressões do
`perf-report` continuam casando; confira com `test_perf_report.py`). A tradução não muda: `fingerprint.sh check` fica OK sem
regenerar. Nenhuma política nova, nenhuma variável nova. Os contadores de `EDEN_BACK_THREAD_STATS` ficam onde estão.

**Custo.** Com tudo desligado continua rodando: nada no caminho saudável; um `fetch_add` relaxado por ocorrência nos ramos de
falha (o do índice além do pool ocorre por draw no Fire Emblem, 4,2 milhões por partida em S16.40, ao lado de um
`LogBudget::Next` que já é um laço de CAS); um mutex por criação de pipeline (fora do draw); o bloco uma vez por partida. Não
pede A/B próprio: vai na medida de saldo que já está devida (`windows-pending.md`).

**Testes (todo caso novo falha sem o código, por mutação dita).** `src/tests/video_core/health.cpp`, puro: texto dourado de
`FormatHealth` (tudo zero; um sinal por grupo; entrada de tradução de cada gravidade), reinício por sessão, o ledger contando
um hash uma vez, o diferencial das duas formas de `StorageBufferSize` e a classificação do motivo da entrada de textura.
Entra num harness existente (procure antes: `storage-cache-harness` já cobre `storage_buffer_size.h`); diga qual e por quê.
`msvc-check` sobre a entrega; `code_index.py --check`; `fingerprint.sh check`.

**Não compila na nuvem** (só `msvc-check`): `buffer_cache.h`, `texture_cache.h`, `vk_rasterizer.cpp`, `shader_cache.cpp`,
`core.cpp`. O primeiro build do usuário é a primeira compilação desses sítios.

**Windows, o que a rodada precisa mostrar:** o bloco `[Health]` no fim do log de uma partida fechada pelo menu; no Ocarina,
`translation image` com `undeclared_dynamic_pointer_leaf` e `barrier_without_device_memory`; no Fire Emblem, os índices além
do pool e os nulos `unmapped` com os totais que os avisos raleados já davam (S16.40).

**O que derrubaria:** um ramo "de falha" que se mostre caminho normal e quente num jogo de referência com custo medido (sai
o sinal, fica a estatística); texto do bloco que a `vibeden.ps1` ou outra ferramenta não consiga ler sem ambiguidade.

#### 12.6.7 Forma fechada de R7 e de R10 (planejador, 2026-11-14; estrutura lida em `4d2b2304`)

Os dois são mecânicos e **provados inteiros na nuvem**: nenhum muda uma instrução do que roda no jogo.

- **R7, o passe de storage em unidades.** `ir_opt/global_memory_to_storage_buffer_pass.cpp` (1.410 linhas depois do R2)
  vira quatro unidades numa pasta `ir_opt/global_memory/`, no namespace `Shader::Optimization::GlobalMemory` que o R2
  abriu, cada uma com cabeçalho interno e `.cpp`:
  1. **rastreio do endereço** (`StorageBufferAddr`, `Bias`, `TrackResult`, `TrackLowAddress`, o rastreio com e sem viés);
  2. **arrays e tabelas de ponteiros, fases 1 e 2 de M17** (`TableEntryCandidate`, `IsPointerSlot`, `ArrayForm`,
     `OffsetForm`, `DynamicArrayForm`, `DynamicTableEntries`, a coleta de slots, `ResolvePhiBases`,
     `BindPhaseTwoCandidates`, `StorageBufferLimit`);
  3. **provador de alcance das escritas** (`StoreProof`, `StoreExtentProver`, `BufferWriteProof`);
  4. **o passe** (o laço de `GlobalMemoryToStorageBufferPass`, `StorageOffset`, a troca dos opcodes, `JoinStorageInfo`),
     que fica no arquivo de hoje.
  Só movimento: nenhuma função muda de corpo, de assinatura (salvo sair do namespace anônimo) nem de ordem de chamada;
  o que precisar mudar para compilar em unidades separadas é dito por nome no relato. **Prova:** `fingerprint.sh check`
  OK sem regenerar (módulos e linhas de relato dos 1.766 programas iguais); os casos de `native_shader.cpp` caso a caso
  contra a base, com o backend ligado; `git diff --stat` com as linhas movidas (`git diff -M --color-moved` no relato:
  quantas linhas mudaram de texto e quais). O provador ganha o seu primeiro caso direto (uma prova aceita e uma
  recusada, chamando a unidade 3 sem o passe) só se couber sem mexer nele; se não couber, o relato diz o que hoje o
  cobre. `TRANSLATION_REVISION` não sobe. `CMakeLists.txt`, os scripts de `tools/` que listam os fontes do tradutor
  (`ir_suite.sh`, `native-mesh-harness`, `msvc-check` se tiver mapa) e `docs/code-index.md` no mesmo commit.
- **R10, `native_shader.cpp` em arquivos por área.** O arquivo de testes (17,7 mil linhas, 480 casos) vira um
  cabeçalho com os construtores e ajudantes comuns e um arquivo por área (lowering e formas; storage e memória global;
  texturas e handles; mesh e task; controle de fluxo e barreiras; atômicos e lanes; o resto), sem mudar o texto de
  nenhum caso nem as tags. **Prova:** a lista de casos (`--list-tests` com as ocultas) idêntica, e o resultado caso a
  caso igual ao da base nos dois modos em que o arquivo roda hoje (`run.sh` do `native-shader-harness` e `ir_suite.sh`
  com o backend), inclusive os que caem por código não ligado; as mutações de `mutants.sh` derrubam os mesmos casos.
  Os scripts e o `CMakeLists.txt` que citam o arquivo mudam no mesmo commit; `fingerprint.sh check` OK.

#### 12.6.8 Relato: R5, sinais de saúde no ramo de falha e o bloco `[Health]` da partida (codador, 2026-11-14; `fde6ee85..91818e88` e o commit deste relato)

```text
Item: R5. Commits: `fde6ee85`, `f161b9f8`, `e47351f5`, `cae94d84`, `f1df98a5`, `c52238e9`, `9bccc548`, `91818e88` e o deste relato (9 commits, branch `refactor-lowering`, sobre `74f569f6`). Relato: `architecture-plan.md` 12.6.8.
Harnesses: ir_suite `NATIVE_IR_TEST=health.cpp` '[health]': 9 casos / 465 asserções; storage-cache-harness (`run.sh`): 28 casos (um novo), opt e ASan+UBSan × estatísticas off/on/verify × sementes 1, 11, 12, as 18 execuções verdes (1.324, 1.370 e 1.377 asserções conforme o modo); ir_suite [degradations] com o backend: 33 casos / 4.586 asserções; impressão digital `fingerprint.sh check` OK (1.899 programas, 1.766 módulos e linhas de relatório; digest 1c938d85, revisão 7, cache do Vulkan 46), sem regravar; test_perf_report.py 28 testes (26 + 2), os 44 sinais de `HEALTH` intactos; code-index --check 0 problemas.
Mutações: 22 de 22 derrubadas por asserção; controle sem mutação 0 falhas (465 asserções). Lista abaixo.
msvc-check: 13 file(s): 12 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s) (contra `74f569f6`; o não verificado é `src/core/core.cpp`, falta `tz/tz.h`).
Não compilou na nuvem: `core.cpp` (nem o msvc-check), `vk_rasterizer.cpp`, `texture_cache.h`, `shader_cache.cpp`, `back_thread_stats.cpp` (estes quatro só pela sintaxe do msvc-check); os métodos de `buffer_cache.h` tocados compilam extraídos no storage-cache-harness.
Só o Windows confirma: o build; o bloco `[Health]` no fim do log de uma partida fechada pelo menu; os totais contra os avisos raleados (S16.40).
Custo esperado: nada no caminho saudável; um `fetch_add` relaxado por ocorrência nos ramos de falha (o do índice além do pool ocorre por draw no Fire Emblem, ao lado do `LogBudget::Next` que já existia); um mutex por programa com degradação dita, na criação do pipeline; o bloco uma vez por partida. Vai na medida de saldo devida.
Lacunas locais decididas: ver "Decisões locais" abaixo.
Parei por: fim da entrega.
```

**O que mudou, por commit.**

| Commit | O quê |
| --- | --- |
| `fde6ee85` | `video_core/health.h` (lista `VIDEO_HEALTH_SIGNS`, 24 sinais em três grupos, `static_assert` de consistência; `NoteHealth`; `NoteProgramHealth` com o livro de hashes; `BeginHealthSession`, `TakeHealthSnapshot`, `FormatHealth`); `health.cpp` (`ReportHealth`); as peças puras dos ramos: `StorageBufferSize` com chamável só no ramo de queda (a forma de três argumentos passa um vazio), `NoteNvnStorageFallback`, `HealthSignOf(NativeStorageNull)` em `storage_buffer_size.h`; `texture_cache/view_null_reason.h` (`InvalidTextureEntryReason`); `src/tests/video_core/health.cpp` |
| `f161b9f8` | `BeginHealthSession` em `BackStats::BeginSession`; `ReportHealth` em `System::ShutdownMainProcess`, depois de `ListDiag::EndSession`; a marca de sessão aberta (`CloseHealthSession`) |
| `e47351f5` | `buffer_cache.h`: os seis motivos nativos e o corte (`ApplyNativeStorageEffects`), o uniforme não mapeado (`BindGraphicsUniformBuffer`), o NVN nulo por motivo (o `LOG_DEBUG` vira aviso com `LogBudget`, índice do cbuf, endereço, mapeado e total) e a queda sem palavra de tamanho pelo chamável; caso novo no storage-cache-harness |
| `cae94d84` | `texture_cache.h` (CRLF preservado): índice de vista e de sampler além do pool; o motivo da entrada recusada, classificado depois de `IsValidEntry` dizer não (aviso com `LogBudget` em `view_null_unmapped`); `view_null_no_image` no `!image_id` de `CreateImageView` (aviso com `LogBudget`) |
| `f1df98a5` | `NoteProgramHealth` chamado por `NoteProgramDegradations` |
| `c52238e9` | `barrier_without_device_memory` de `Image` para `Informational`, com o motivo na descrição; assertiva nova em `shader_degradations.cpp` |
| `9bccc548` | `perf_report.py --summary`: linhas `health session ...` com o último bloco `[Health]` do log (e quantas sessões o log tinha), ou a linha que diz que o bloco falta |
| `91818e88` | `vk_rasterizer.cpp`: recusas nos sítios que passam evento de recusa (fora do lambda `note_outcome`) |

**O bloco, texto exato** (cinco linhas Info de `HW_GPU`, uma vez por partida; `N` conta sinais, não ocorrências). Exemplo (o
texto dourado de `health.cpp`, casos "One sign per group" e "translation line"; numa partida real as linhas vêm juntas):

```text
[Health] session summary: signs that weigh and are not zero: 5 (storage 2, textures 1, rejections 1, translation image 1)
[Health] translation: programs said 3; image: untracked_global_access=1/3; precision: fp64_lowered_to_fp32=2/3; informational: loop_safety_guard=1/5
[Health] storage: native_null_unmapped=5 uniform_unmapped=1
[Health] textures: view_index_past_pool=7 view_null_address_zero=3
[Health] rejections: dispatch_grid_limit=2
```

Partida saudável: `... not zero: 0 (storage 0, textures 0, rejections 0, translation image 0)`, `translation: none` (ou só
`precision`/`informational`, com `image: none`) e `storage: none`, `textures: none`, `rejections: none`. Em `translation`, cada
entrada é `nome=programas/ocorrências`; uma gravidade vazia imprime `none`.

**Sinais (`health.h`).** storage: `native_null_unmapped`, `native_null_no_contiguous_run`, `native_null_empty_range`,
`native_null_table_holder_null`, `native_null_table_entry_unmapped`, `native_null_table_entry_null`,
`native_null_slot_unmapped` (desde `gpu-contract-inventory.md` 7.9.59), `native_clipped`,
`uniform_unmapped`, `nvn_null_unmapped`, `nvn_null_size_zero`, `nvn_no_size_word` (não pesa), `nvn_clipped_at_ceiling`.
textures: `view_index_past_pool`, `sampler_index_past_pool`, `view_null_address_zero` (não pesa, sem aviso),
`view_null_address_out_of_range` (sem aviso), `view_null_unmapped`, `view_null_no_image`. rejections: `draw_no_pipeline`,
`draw_configure` (Configure e limites do mesh), `draw_exception`, `dispatch_no_pipeline`, `dispatch_configure`,
`dispatch_grid_limit`.

**Decisões locais.**
- `nvn_no_size_word` conta toda queda sem palavra de tamanho e não pesa (o binding cobre o mapeado até 8 MiB, nada se perde);
  `nvn_clipped_at_ceiling` conta, além dele, a queda com mais de 8 MiB mapeados, e pesa. Não são exclusivos.
- `ReportHealth` imprime só uma vez por sessão começada (`CloseHealthSession`, um `atomic<bool>` posto por
  `BeginHealthSession`): o `ShutdownMainProcess` também roda depois de um `Load` que falha antes da sessão e numa segunda
  parada, e sem a marca imprimiria de novo o bloco do jogo anterior. Não é contrato novo: o dono e a ordem são os do gancho
  existente.
- `ReportHealth` mora em `video_core/health.cpp` (o cabeçalho fica puro, sem log); a classificação da entrada de textura em
  `texture_cache/view_null_reason.h`, com o limite `1 << 40` repetido de `IsValidEntry` (que não mudou).
- `NoteProgramHealth` não toma o mutex quando o programa não tem entrada dita; um programa assim não entra no livro e conta
  se reaparecer com entradas.
- `draw_exception` conta só a captura de `Shader::Exception`, sempre ativa; outra exceção num draw (deduzida no `SCOPE_EXIT`
  que depende das estatísticas) e qualquer exceção num dispatch (não há captura em `DispatchCompute`) ficam fora, como o
  desenho manda.
- O teste puro roda pelo `ir_suite.sh` com `NATIVE_IR_TEST=health.cpp` (o cabeçalho lê a lista de degradação e a
  `Shader::Info`); a fiação do cache de buffers ganhou um caso no storage-cache-harness, que já extrai os métodos reais.
- O `perf-report` mostra o bloco como veio, sem reinterpretar números; o que falta diz "absent is not healthy".

**Mutações (22 de 22 derrubadas por asserção; controle 0).** `[health]` (14): total sem `n`; `weighs` ignorado; livro
ignorado; `DegradationSaidFor` ignorado; livro não limpo; sinais não zerados; entradas de imagem fora do resumo; gravidade na
casa errada; marca de sessão sempre verdadeira; nota da queda em todo NVN; teto com `>=`; motivo nulo trocado; limite de
textura com `>`; programa limpo entrando no livro. storage-cache-harness (5): queda NVN sem nota; motivos NVN trocados; uniforme
sem nota; corte sem nota; nulo nativo sem nota. `[degradations]` (1): a barreira de volta a `Image`. test_perf_report (2): o
primeiro bloco no lugar do último; a linha de bloco ausente tirada. Duas tentativas não contam: uma com padrão inexistente
(pulada pelo script, refeita no sítio certo) e uma que não mudava o comportamento (`[] or [...]`, refeita como `return []`).

**Impressão digital.** A linha do `EDEN_NATIVE_INFO_REPORT` não tem coluna de gravidade, então a mudança da barreira não move
nada: `check` (completo, não só `check-modules`) OK no estado final, digest 1c938d85, igual ao de 12.6.5a; arquivo não regenerado.

**Custo com tudo desligado (5.10).** Continua rodando: nada no caminho saudável (o chamável do NVN só é chamado no ramo de
queda; a classificação da entrada só depois de `IsValidEntry` falso; as recusas nos seus ramos). Nos ramos de falha, um
`fetch_add` relaxado por ocorrência; o índice além do pool é o único que ocorre por draw num jogo de referência (FE, ~4,2
milhões por partida em S16.40), ao lado do laço de CAS do `LogBudget` que já estava ali. Um `scoped_lock` por programa com
degradação dita (fora do draw). Não foi medido.

**Procure antes de construir.** Achado e reaproveitado: `common/log_budget.h` (o molde de atômicos e os avisos novos);
`shader_recompiler/degradation.h` (o molde da lista X e do `static_assert`; o bloco soma as suas entradas);
`Shader::DegradationSaidFor`/`WorstDegradation`/`DegradationCount` (as entradas ditas por programa); o gancho
`BackStats::BeginSession` e o fim em `ShutdownMainProcess` (os da `LogBudget` e do `ListDiag`); `NativeStorageNull` e os
totais do processo (ficam; o sinal soma ao lado); `tools/storage-cache-harness` (já extrai `StorageBufferBinding`,
`ApplyNativeStorageEffects`, `BindGraphicsUniformBuffer`: ganhou um caso e o include de `log_budget.h`); `ir_suite.sh` com
`NATIVE_IR_TEST` para o teste puro; `work_outcomes.h` (a separação pulado/recusado). Não serviu: `BackStats` (só com as
estatísticas ligadas), por isso o sinal é próprio.

**Nota ao planejador.** O "Windows, o que a rodada precisa mostrar" de 12.6.6 pede `barrier_without_device_memory` em
`translation image` no Ocarina; pelo item 4 do mesmo desenho ela agora sai em `informational`, não no resumo.

**Linha sugerida para `AGENTS.md` 6** (cobertura do storage-cache-harness), célula "Cobre": "... e a máscara de 128 bits dos
storage buffers de compute (`buffer_cache/compute_storage_mask.h`, 7.9.50); os sinais de saúde dos ramos de falha de storage
(R5, `architecture-plan.md` 12.6.6)". E, se o planejador quiser listar o teste puro: `health.cpp` por
`NATIVE_IR_TEST=health.cpp ir_suite.sh '[health]'` (já está em `code-index.md`).

**Não rodou:** Windows (build, bloco no log real); `policy-harness` (nenhuma política tocada); `native_shader.cpp` caso a caso
(a tradução não mudou: `check` da impressão digital OK); o caminho GL (`gl_rasterizer.cpp` não ganhou recusas: o desenho nomeia
só o `vk_rasterizer.cpp`).

#### 12.6.9 Relato: R7, o passe de storage em quatro unidades (codador, 2026-11-14; `dcac0847`, `b359ce8d` e o commit deste relato)

```text
Item: R7. Commits: `dcac0847`, `b359ce8d` e o deste relato (3 commits, branch `refactor-lowering`, sobre `244a7992`). Relato: `architecture-plan.md` 12.6.9.
Harnesses: impressão digital `fingerprint.sh check` OK sem regravar (1.899 programas; 1.766 módulos e linhas de relatório; digest 1c938d85, revisão 7, cache do Vulkan 46); `native_shader.cpp` caso a caso com o backend ligado, na base `244a7992` e na entrega: 475 casos na base e 476 na entrega (o caso novo), nenhum caso comum muda de resultado (473 passam, os mesmos 2 dão SIGSEGV), o novo passa; ir_suite '[store-extent],[storage-write-extent]': 8 casos / 19.860 asserções; native-shader-harness `run.sh` 4 casos / 104 asserções; code-index --check 0 problemas.
Mutações: `store_extent_mutants.py` com os grupos novos por arquivo: 50 de 50 derrubadas por asserção (cabeçalho `storage_write_extent.h` 13, `address_tracking.cpp` 4, `store_extent_prover.cpp` 27, passe 6), controle sem mutação 0 de 8 casos em cada grupo; native-shader-harness `mutants.sh` 6 de 6 (lowering, não toca este arquivo).
msvc-check: 9 file(s): 9 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope (contra `244a7992`).
Não compilou na nuvem: nenhum (as unidades e o passe compilam no ir_suite e cada uma sozinha com -Wall -Wextra, sem aviso).
Só o Windows confirma: o build (MSVC com as unidades novas no CMakeLists.txt).
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; na tradução, chamadas entre unidades deixam de poder ser expandidas em linha pelo compilador (sem LTO), custo de tradução não medido.
Lacunas locais decididas: o cabeçalho comum `storage_info.h`; onde ficam `Track`, `CollectStorageBuffers`, `ProveWriteExtents` e os invólucros `IsGlobalMemory`; o `using namespace` no passe; o caso direto do provador (abaixo).
Parei por: fim da entrega.
```

**O que foi para onde** (linhas do arquivo de `244a7992`; "movidas" conta as linhas de lá, inclusive as em branco de dentro dos
trechos):

| Arquivo (`ir_opt/`) | Linhas hoje | Movidas de lá | O quê |
| --- | --- | --- | --- |
| `global_memory/storage_info.h` (comum) | 140 | 106 (29–45, 55–143) | `StorageBufferAddr`, `StorageInst`, os `using` de `flat_set`/`small_vector` e dos conjuntos, `TrackResult`, `DynamicLeaf`, `PendingAccess`, `StorageInfo` |
| `global_memory/address_tracking.h`, `.cpp` (unidade 1) | 38 + 389 | 4 + 355 (165–168; 47–53, 145–154, 159–163, 170–214, 513–678, 680–801) | `LowAddrInfo` (cabeçalho), `Bias` e `MeetsBias` (internos), os invólucros `IsGlobalMemory`/`IsGlobalMemoryWrite` de instrução, `TrackLowAddress`, `Track` (interno), `CollectStorageBuffers` (o rastreio com e sem o viés do NVN) |
| `global_memory/pointer_tables.h`, `.cpp` (unidade 2) | 40 + 449 | 418 (216–251, 253–368, 370–511, 1190–1201, 1203–1250, 1252–1315) | `TableEntryCandidate`, as constantes, `IsPointerSlot`, `ArrayForm`, `OffsetForm`, `DynamicArrayForm` (internos), `CollectPointerSlots`, `DynamicTableEntries`, `StorageBufferLimit`, `ResolvePhiBases` (interno), `BindPhaseTwoCandidates` |
| `global_memory/store_extent_prover.h`, `.cpp` (unidade 3) | 34 + 337 | 6 + 312 (1134–1139; 870–1132, 1141–1189) | `BufferWriteProof` (cabeçalho), `StoreProof` e `StoreExtentProver` (internos, com o `using GlobalMemory::GlobalWriteWidth`), `ProveWriteExtents` |
| `global_memory_to_storage_buffer_pass.cpp` (unidade 4) | 200 | 187 (1–26, 156–157, 803–868, 1318–1410) | o `using GlobalMemory::GlobalToStorage`, `StorageOffset`, `ReplaceLoad`/`Write`/`Atomic`, `Replace` (internos, como antes), `GlobalMemoryToStorageBufferPass`, `JoinStorageInfo` |

As 22 linhas de `244a7992` que não estão em trecho nenhum são as em branco entre trechos e as três de moldura (o `namespace
Shader::Optimization {` e o `namespace {` do topo, o fecho do anônimo); o arquivo novo do passe tem a sua moldura própria.

**Contagem de linhas movidas e mudadas.** `git diff -M --stat 244a7992 dcac0847`: 12 arquivos, 1.485 inserções, 1.233 remoções
(o passe: 8 inserções e 1.218 remoções; sete arquivos novos). Comparação por conjunto de linhas (script do relato, linhas não vazias): as **1.353
linhas não vazias** do arquivo antigo estão **todas** nos arquivos novos com o mesmo texto; **nenhuma linha antiga foi removida
ou alterada**. `git diff --color-moved=plain --color-moved-ws=allow-indentation-change 244a7992 dcac0847` nos mesmos arquivos:
1.218 linhas removidas, todas marcadas como movidas; 151 linhas novas não vazias fora de bloco movido, que são **todas
moldura**, nesta lista:
- licença: seis linhas por arquivo novo (as duas de Eden e yuzu do arquivo de origem e as duas de "Vibeden contributors",
  porque a divisão é nossa e o `code-index` precisa ver os arquivos), 7 arquivos;
- `#pragma once` e os `#include` de cada arquivo novo; no passe, 4 `#include` novos (os cabeçalhos das unidades), nenhum tirado;
- `namespace Shader::Optimization::GlobalMemory {` e o fecho, por arquivo; os pares `namespace {` / `} // Anonymous namespace`
  que cercam o que continua interno (3 em `address_tracking.cpp`, 2 em `pointer_tables.cpp`, 1 em `store_extent_prover.cpp`);
- as declarações dos cabeçalhos (cópia da primeira linha da definição, terminada em `;`): `IsGlobalMemory(const IR::Inst&)`,
  `IsGlobalMemoryWrite(const IR::Inst&)`, `TrackLowAddress`, `CollectStorageBuffers`, `TableEntryCandidate`,
  `CollectPointerSlots`, `DynamicTableEntries`, `StorageBufferLimit`, `BindPhaseTwoCandidates`, `ProveWriteExtents`;
- comentários novos: um de cabeçalho por arquivo `.h` (o que a unidade é), uma linha "Moved without change from
  global_memory_to_storage_buffer_pass.cpp" em `storage_info.h` e nos três `.cpp`, e um sobre os invólucros em
  `address_tracking.h`;
- no passe: `using namespace GlobalMemory;` e as duas linhas de comentário sobre ele.

**O que mudou para as unidades compilarem em separado, um a um.** (1) **Saíram do namespace anônimo e ganharam ligação externa**
em `Shader::Optimization::GlobalMemory`: `IsGlobalMemory(const IR::Inst&)`, `IsGlobalMemoryWrite(const IR::Inst&)`,
`TrackLowAddress`, `CollectStorageBuffers`, `TableEntryCandidate`, `CollectPointerSlots`, `DynamicTableEntries`,
`StorageBufferLimit`, `BindPhaseTwoCandidates`, `ProveWriteExtents`; e os tipos de `storage_info.h`, `LowAddrInfo` e
`BufferWriteProof`, que passam ao namespace com nome. Nenhum outro arquivo de `src/` define esses nomes nesse namespace
(conferido por `grep`). (2) Os invólucros `IsGlobalMemory`/`IsGlobalMemoryWrite` de instrução agora ficam no mesmo namespace das
formas de opcode de `global_memory_opcodes.h`, como sobrecarga: o corpo `return GlobalMemory::IsGlobalMemory(inst.GetOpcode());`
continua igual e escolhe a forma de opcode pela assinatura. (3) O passe lê os nomes das unidades sem qualificar pelo `using
namespace GlobalMemory;`; o `using GlobalMemory::GlobalToStorage;` antigo continua no anônimo do passe e o `using
GlobalMemory::GlobalWriteWidth;` continua, igual, no anônimo do provador. (4) Os argumentos padrão de `Track` continuam na
definição: `Track` é interno à unidade 1, sem declaração em cabeçalho. **Nenhum corpo, assinatura ou ordem de chamada mudou.**

**Decisões locais.** (a) **`storage_info.h` como cabeçalho comum, sem `.cpp`**: `StorageBufferAddr` e `TrackResult` (que o
fechamento põe na unidade 1) são lidos pelas quatro unidades através de `StorageInfo`, e `DynamicLeaf`/`PendingAccess` pela 1 e
pela 2; um cabeçalho só para os tipos evita que a unidade 2 dependa da 1 por causa deles. `Bias` só a unidade 1 usa e foi para o
anônimo dela. (b) **`Track` e `CollectStorageBuffers` na unidade 1** ("o rastreio com e sem viés"); a unidade 1 chama
`TableEntryCandidate`, `CollectPointerSlots` e `DynamicTableEntries` da 2, e a 2 chama `TrackLowAddress` da 1 (dependência nos
dois sentidos entre os `.cpp`, pelos cabeçalhos; nenhum ciclo de inclusão). (c) **`ProveWriteExtents` na unidade 3**: é quem
constrói os `BufferWriteProof`; `StoreExtentProver` fica interno, e o caso direto chama `ProveWriteExtents`. (d) **Os invólucros
`IsGlobalMemory`/`IsGlobalMemoryWrite` de instrução** declarados em `address_tracking.h` e definidos em `address_tracking.cpp`
(usuários: unidades 1 e 3 e o passe). (e) **`using namespace`** no passe em vez de uma lista de `using` por nome: uma linha, e o
passe é o único consumidor. (f) Nome da pasta: `ir_opt/global_memory/`, como o fechamento.

**Unity build e cabeçalhos pré-compilados.** Procurados nos `CMakeLists.txt` e `*.cmake` do projeto (`UNITY_BUILD`,
`precompile_headers`, `SKIP_UNITY`, `pch`, `jumbo`) e em `tools/windows`: **não há** (a única menção é o comentário do `/Zm` em
`src/CMakeLists.txt`). Mesmo assim, as quatro unidades compilam juntas numa unidade só: `tools/native-shader-harness/pass_unit.cpp`
as inclui (os nomes internos dos quatro anônimos não colidem), o que um unity build futuro também precisaria.

**Listas de fontes.** `src/shader_recompiler/CMakeLists.txt`: os sete arquivos novos. `ir_suite.sh` e `tools/native-ir-diff/run.sh`
acham os `.cpp` de `ir_opt` por `find` recursivo (os objetos novos aparecem como `src_shader_recompiler_ir_opt_global_memory_*`;
nada a mudar). `tools/native-shader-harness/pass_unit.cpp` incluía o passe inteiro para `store_extent_mutants.py` compilar a cópia
mutada; agora inclui as quatro fontes, e o script separa as mutações do passe por arquivo (`TRACKING_MUTATIONS` em
`address_tracking.cpp`, as três saídas que deixam uma escrita global; `PROVER_MUTATIONS` em `store_extent_prover.cpp`;
`PASS_MUTATIONS` no passe, os descritores e o `JoinStorageInfo`), com o texto de cada mutação igual, e tira da ligação os quatro
objetos. Nenhum outro script de `tools/` cita o arquivo (`grep global_memory_to_storage_buffer_pass tools/`); o
`native-mesh-harness` só compila o backend; o `msvc-check` não tem lista de fontes. **`gpu-contract-harness`:** não compila o
arquivo (nenhuma menção a `shader_recompiler` ou `ir_opt` nos scripts dele): não rodou. `docs/code-index.md`: quatro linhas novas.

**O caso direto do provador** (`b359ce8d`, "The store extent prover answers on its own, without the pass", `[native-gpu][store-extent]`
de `native_shader.cpp`): monta com o `StoreExtentProgram` existente a `StorageInfo` que o passe teria coletado para um buffer e
chama `GlobalMemory::ProveWriteExtents` direto; prova aceita (ponteiro + 8 × local x + 16: limitado, fim 20, passo local 8) e
recusada (produto de dois valores: `NotAffine` com detalhe `IMul32`, alcance desconhecido); confere que nada foi trocado (a escrita
continua `WriteGlobal32`). Coube sem mexer no provador. Mutações que o derrubam (entre as 50 acima): `end-without-width`, `unproven-store-skipped` e `product-of-values-accepted`; as outras do provador caem nos casos que passam pelo passe. **A execução das mutações** passou do limite de 30 minutos de um comando em segundo plano depois de 42 (cabeçalho, rastreio e 25 do provador); as 8 que faltavam (`nvn-program-analysed`, `graphics-stage-analysed` e as 6 do passe) rodaram numa segunda execução, com o seu controle.

**Não rodou:** Windows (build do MSVC); `gpu-contract-harness` (não compila o arquivo); as mutações do `mutants.sh` do
native-shader-harness rodaram (6 de 6), mas cobrem o lowering, não este arquivo; o caminho GL e GLASM não têm nada próprio aqui
(o passe é comum aos backends e a impressão digital cobre o SPIR-V).

#### 12.6.10 Leitura do planejador sobre R5 e R7, ensaio da integração e o que fica para depois do `main` (2026-11-14; `fde6ee85..4c155bd7`)

- **R5, conferido pelo planejador (verificado):** lidos no diff os sítios que a nuvem não compila (`buffer_cache.h`,
  `texture_cache.h`, `vk_rasterizer.cpp`, `core.cpp`, `back_thread_stats.cpp`, `shader_cache.cpp`): cada `NoteHealth` está
  dentro de um ramo que já devolvia nulo, cortava ou recusava; `InvalidTextureEntryReason` segue os três testes de
  `IsValidEntry` (`texture_cache/util.cpp`) na mesma ordem; o draw adiado pela compilação em segundo plano não conta como
  recusa. `msvc-check` rodado por ele sobre `74f569f6`: 13 arquivos, 0 achados. Contagens de casos e mutações: do relato
  12.6.8. Aceitos: a flag de sessão (`CloseHealthSession`), os dois sinais do NVN não exclusivos, a recusa por exceção só
  no `catch` de draw, as recusas do OpenGL fora (o desenho só nomeava o Vulkan).
- **R7, conferido pelo planejador (verificado):** `fingerprint.sh check` OK na ponta sem regravar (digest `1c938d85`, o
  mesmo de antes) e `docs/dumps/translation.fingerprint` sem diferença contra `244a7992`; `git diff -M --stat`: 1.485
  inserções e 1.218 remoções em 10 arquivos de `src`, o passe com 8 linhas novas. A contagem de linhas movidas e as 50
  mutações: do relato 12.6.9.
- **Uma leitura de saúde que muda como se lê o R5 no Fire Emblem:** `view_index_past_pool` e `sampler_index_past_pool`
  vão marcar toda partida do jogo, porque as palavras lidas como handle são dado de ponto flutuante
  (`native-shader-gaps.md` S16.42, no `dev`). Não é regressão; a origem (qual descritor lê palavras a mais) é item de
  ruído, depois do `main`.
- **Ferramenta:** o `msvc-check` ganhou no `dev` as raízes de include de `externals/glad/include` e `externals/tz`
  (`1a8eb243`); `gl_shader_cache.cpp` e `core.cpp`, que saíam como `not checked` em R1, R4 e R5, passam a ser conferidos.
- **Ensaio da integração (verificado, comandos rodados pelo planejador):** a branch rebaseada sobre o `dev` `1a8eb243`
  num branch de ensaio (27 commits, nenhum conflito; o `validation-log.md` com `merge=union`): `msvc-check` sobre a
  faixa inteira com a ferramenta nova, **62 arquivos, 62 conferidos, 0 achados**; `code_index.py --check` 0 problemas;
  `fingerprint.sh check` OK; `test_perf_report.py` 28 testes. O branch de ensaio foi apagado: o rebase de verdade é o da
  integração, que registra a correspondência de SHAs. Conferido também por script: os 67 campos de `DeviceCaps` (R3) são
  preenchidos em `vk_pipeline_cache.cpp` cada um pelo getter que o cabeçalho documenta para ele.
- **O que fecha a parte de refatoração do portão do `main`, e o que fica para depois (decisão do planejador; o usuário
  corrige se faltar ou sobrar):** entram **R1 a R5 e R7**, que são os que respondem a uma classe de defeito já vivida (cache
  velho escondendo correção, opcode sem rastreio calado, réplica que diverge do produto, degradação sem canal, falha de
  ligação sem contagem) e o que cada fase de M17 edita. Ficam para depois do `main`, com o motivo:
  - **R6** (decodificação do handle em cabeçalho): mexe em `ConfigureImpl`, no caminho de todo draw; pede medida de saldo
    própria e não tem defeito aberto que dependa dele.
  - **R10** (dividir `native_shader.cpp`): vinte scripts de `tools/` leem ou mutam esse arquivo; provar que cada um continua
    derrubando os mesmos casos pede horas de mutações, e um harness quebrado em silêncio custa mais do que o arquivo grande.
    Entra numa sessão própria, sem build do usuário esperando.
  - **R8, R9, R11, R12:** sem defeito documentado atrás (R8, R11), mudança de como as chaves são lidas que mexe nos perfis
    do usuário (R9) ou levantamento ainda por fazer (R12). Entram quando a área for tocada, como manda `AGENTS.md` 4.

#### 12.6.11 Parecer dos blocos R1–R5/R7 guardados em `d6fdafc` (revisor, 2026-11-14)

**Veredito:** R1 `bloqueado` por **R1-B1**; R5 `bloqueado` por **R5-B1**. R2/R3/R4/R7 `aprovado` por leitura
quanto aos respectivos movimentos e instrumentação. São peças independentes. Os relatos 12.6.1–12.6.10 estão
**no `tempo` `d6fdafc`, não no `dev` `84d19a3`**; esta subseção registra a revisão sem integrar código. R7
conserva 7.9-B9 no rastreio movido e não o resolve. Nenhum desses pareceres autoriza avançar o `main`.

- **[B] R1-B1: execução fatal pode virar impressão digital válida.** (Verificado)
  `fingerprint.sh:47-57` captura e imprime qualquer retorno do caso, sem classificar falha; `fingerprint.py`,
  `measure:87-89`, só exige `test cases` nos totais. Catch2 também imprime totais de um caso com sinal fatal.
  Log de um caso mínimo Catch2 que executou `raise(SIGSEGV)` (sinal -11), seus totais e fixture com programa
  sem módulo são aceitos por `measure`; `write` sai 0 e `check` dessa referência também sai 0. Não foi crash do
  emulador nem execução do wrapper completo: a perda do status no wrapper foi conferida por leitura. **Fecha quando:** `write` e `check` recusam sinal/fatal, falha de ferramenta,
  seleção vazia e rodada incompleta, distinguindo-os das falhas normais de asserção conhecidas do corpus; testes
  de wrapper/medidor cobrem esses casos e a rodada completa permanece comparável. Subir a revisão/base não pode
  transformar execução inválida em sucesso. Não pede que os 14 erros conhecidos de tradução sejam corrigidos aqui.
- **[B] R5-B1: ledger por hash esconde degradação de outro pipeline.** (Verificado)
  `health.h:184-200`, `NoteProgramHealth`, abandona todo Info posterior do mesmo hash. Um primeiro pipeline com
  `undefined_u32_values=1` seguido de outro com `untracked_global_accesses=1` imprime `translation image 0` e
  `image: none`. Com outro hash, o mesmo Info conta 1: controle causal. Ambientes distintos do mesmo código
  são reais (S16.33: variantes de cbuf por pipeline); não existe invariante de Info único por hash. O desenho
  12.6.6 já exigia o primeiro hash, então **o defeito está também no desenho**, não é desvio do codador.
  **Fecha quando:** degradação nova numa variante posterior é preservada, o resumo não depende da ordem de
  construção dos pipelines e repetição idêntica não infla programas/ocorrências; definir e testar a agregação
  por motivo/variante. Não exige uma implementação específica de ledger.
- **R2/R3/R4/R7, restante lido:** tabela de globais exaustiva e oracle congelado; DeviceCaps preenchido pelos
  getters e funções compartilhadas pelo produto/caso oculto; degradação com destino explícito por programa no
  frontend e backend, sem registro por thread; unidades do passe com estado por chamada e CMake atualizado.
  Shutdown do R5 imprime depois do reset da GPU/Host1x/serviços, não antes da união dos produtores. Nenhum [B]
  novo de dono/lifetime encontrado nesses pontos.
- **[D] R3-D1:** a extração elimina a cópia do PipelineCache, mas ainda depende da réplica das regras do Device.
  Manter o limite Vulkan ≥1.3 e os dois fatos reais explícitos, sem afirmar paridade em outros drivers.
- **[D] R5-D1:** índice fora do pool ocorre milhões de vezes no FE; um ramo denominado falha não é frio por
  definição. O fetch_add extra continua com stats desligadas. Custo entra no saldo do FE já previsto, conforme
  12.6.6; se medido acima do orçamento, retirar o sinal desse caminho conforme o próprio desenho.
- **[D] R7-D1:** movimento conserva o comportamento defeituoso herdado de M17; quando 7.9-B9 for corrigido no
  `dev`, trazer o delta também para `global_memory/address_tracking.cpp` antes da integração. Conferir não só
  conflitos textuais: a impressão digital não substitui o caso novo de dois bancos.
- **Fora do diff:** S16-B1 pertence ao proof.sh já no dev, independente da impressão digital de R1; ambos os
  wrappers precisam recusar execução incompleta. Logs-B1/B2 continuam sem delta.

**Rodou:** duas sondas novas: log fatal real de 1 caso Catch2 no Python real (`write` 0/`check` 0 indevidos); header health real
em C++20/O2 (motivo perdido para hash repetido, presente para outro hash). Detalhes e limites em
`history/reviewer-2026-11-14.md` 2.3–2.4. **Não rodou:** fingerprint/corpus/IR, mutações, sanitizers e msvc-check
já relatados no tempo; sem integrar a branch, sem MSVC, GPU, jogo ou A/B. R6/R8–R12 continuam fora da entrega.

#### 12.6.12 A branch rebaseada sobre o `dev` `b5ebb5b7`: correspondência de SHAs (planejador, 2026-11-14; era 12.6.11 nesta branch até `df76cfc1`: o número 12.6.11 é do parecer do revisor, que está no `dev` `c6fb0b19`)

O usuário passou o `dev` ao revisor e a outro planejador; esta linha segue na branch `refactor-lowering`, que foi rebaseada
sobre o `dev` `b5ebb5b7` (que já tem a fase 2 de M17 e a ordem das escritas de compute, `native-shader-gaps.md` S16.44). Os
relatos 12.6.1 a 12.6.10 citam os SHAs de antes; valem os de depois: `a4a82e49` → `af37653e`, `6cf77d5f` → `b9cb2e68`, `6e0820c3` → `462194a9`, `c3c77c7f` → `8e02f4ae`, `bcb6863c` → `845327aa`, `440e7035` → `48025893`, `bb8a6c7a` → `1c9c581a`, `bfe98c22` → `55150450`, `39afbb30` → `9c59503c`, `4d2b2304` → `f06b9811`, `a301ba63` → `86272939`, `224b1b64` → `31808bbb`, `8c037463` → `ea4095f0`, `9ade269c` → `5a0dfa63`, `74f569f6` → `36031760`, `fde6ee85` → `546ea476`, `f161b9f8` → `f25b1f39`, `e47351f5` → `451da62b`, `cae94d84` → `77a86b27`, `f1df98a5` → `ff62decd`, `c52238e9` → `d6b7e176`, `9bccc548` → `47b8f03e`, `91818e88` → `92b8f3e3`, `244a7992` → `634f457c`, `dcac0847` → `2e064834`, `b359ce8d` → `e1c90fe8`, `4c155bd7` → `77553476`, `4b2f6a88` → `c71045ef`. Um conflito só no rebase, em
`docs/handoff-coder.md` (ficaram as linhas dos dois lados). **Conferido na árvore rebaseada (rodado pelo planejador):**
`msvc-check` sobre `b5ebb5b7`, 62 arquivos, 62 conferidos, 0 achados; `code_index --check` 0 problemas;
`policy-harness/run.sh` verde; `fingerprint.sh check` OK (digest `1c938d85`, revisão 7, cache do Vulkan 46). O estado desta
linha daqui em diante: `docs/handoff-branch.md`.

#### 12.6.13 Fechamento dos bloqueantes R1-B1 e R5-B1 do parecer do revisor (planejador, 2026-11-14; parecer em `architecture-plan.md` 12.6.11 **do `dev`** `c6fb0b19` e `history/reviewer-2026-11-14.md` 2.3 e 2.4 de lá; código lido nesta branch em `df76cfc1`)

Os dois procedem (conferidos pelo planejador no código, abaixo). Nenhum é contestado. O delta volta ao revisor só
nesses dois pontos.

**R1-B1, a impressão digital aceita execução fatal (verificado).** `tools/native-shader-harness/fingerprint.sh` guarda o
retorno do caso em `status` e só o imprime; os totais saem de um `grep` do log; `fingerprint.py`, `measure`, só exige a
palavra `test cases` nos totais. Um caso morto por sinal imprime totais do Catch2 e vira referência válida.

Desenho do reparo (classe localizada; ferramenta de verificação, não mecânica):
1. **O retorno do caso chega ao medidor** (um arquivo `status.txt` na pasta da rodada, escrito pelo wrapper) e é
   conferido contra os totais: o Catch2 devolve o número de casos falhados (no máximo 255). Recusa, em `write`, `check`
   e `check-modules`, com mensagem que diz o motivo e saída diferente de 0: retorno de sinal ou de `timeout` (124, 137
   e todo valor de 128 para cima); retorno diferente do número de casos falhados que os totais dizem; totais ausentes,
   repetidos ou que não casam com a forma exata do Catch2; log com a faixa de erro fatal do Catch2 (`due to a fatal
   error condition`, linha de sinal `SIG… - `) ou com `terminate called`; nenhum caso selecionado (`No test cases
   matched`, zero casos); número de casos diferente do que o wrapper espera para o filtro (constante no script, hoje
   3, dita no cabeçalho dele).
2. **Rodada completa:** o caso oculto escreve, no fim normal do laço sobre a pasta, uma **linha de fecho** no
   `EDEN_NATIVE_INFO_REPORT` (programas lidos, traduzidos, emitidos e recusados). O medidor recusa a rodada sem a linha
   de fecho ou com contagens que não batem com as linhas do relatório e com os módulos em disco. A linha de fecho não
   entra no digest por programa (o medidor a separa), para que os digests de hoje continuem comparáveis; o arquivo
   `docs/dumps/translation.fingerprint` é regenerado só se o formato pedir, e o relato diz.
3. **As falhas conhecidas do corpus continuam aceitas pelo que são:** um caso falhado por asserção (as 14 traduções de
   compute recusadas, 7.9.47), com retorno igual ao número de casos falhados. Não se confunde com execução inválida.
4. **Validade antes da revisão:** as recusas acima rodam antes de qualquer comparação de revisão ou de base; subir a
   revisão não transforma rodada inválida em sucesso.
5. **Nenhum pipeline do wrapper pode engolir um retorno** (`sh` não tem `pipefail`): comandos cujo retorno importa
   escrevem em arquivo e são conferidos um a um. O mesmo padrão em `ir_suite.sh` no trecho que o wrapper usa é
   conferido e dito no relato (S16-B1 do `dev` é o `proof.sh`, de quem cuida do `dev`).
6. **Testes** (`test_fingerprint.py`, com o medidor real): sinal fatal com totais do Catch2 (o caso do revisor),
   retorno 139 com totais normais, retorno que não bate com os totais, totais ausentes, seleção vazia, relatório sem
   linha de fecho, linha de fecho com contagem que não bate, e a rodada válida com a falha conhecida aceita. Cada um
   cai sem o código (mutação dita). A rodada completa do zip continua OK e comparável.

**R5-B1, o resumo de saúde esconde degradação de outro pipeline (verificado; o defeito é do desenho 12.6.6, que mandava
somar só na primeira vez do hash).** `video_core/health.h`, `NoteProgramHealth`: depois da primeira `Info` de um hash,
toda outra é descartada. O mesmo programa tem `Info` diferente por pipeline (ambiente, variantes de cbuf).

Desenho do reparo (classe localizada):
1. **Agregação por programa e por entrada, pelo máximo.** O ledger guarda, por hash, a contagem de cada entrada de
   `Shader::DEGRADATIONS` (zero no começo). A cada `NoteProgramHealth(info, hash, native)`, para cada entrada dita
   (`DegradationSaidFor`): se a contagem nova passa da guardada, as ocorrências da sessão sobem pela diferença, os
   programas daquela entrada sobem em 1 quando a guardada era zero, e a guardada vira a nova. `programs said` conta
   os hashes com alguma entrada diferente de zero, uma vez.
2. **Propriedades, que os testes provam:** degradação nova numa variante posterior aparece; a ordem de construção dos
   pipelines não muda o resumo (o máximo é comutativo); a repetição idêntica não muda nada; contagem menor depois de
   maior não diminui. Por que máximo e não soma: as variantes de um programa repetem quase todas as ocorrências, e a
   soma contaria o mesmo ponto do código uma vez por pipeline.
3. O programa sem nada a dizer continua sem tomar o mutex. O texto do bloco `[Health]` não muda.
4. **Testes** (`src/tests/video_core/health.cpp`): a sonda do revisor (primeiro `undefined_u32_values=1`, depois
   `untracked_global_accesses=1`, mesmo hash: `translation image 1`); as duas ordens dão o mesmo retrato; repetição
   idêntica; 3 depois 5 e 5 depois 3 dão 5; dois hashes somam. Mutações ditas (a de voltar ao "primeiro hash vence"
   tem de derrubar).

**Deixas do mesmo parecer, decididas aqui:**
- **R5-D1 (o sinal do índice além do pool é quente no Fire Emblem):** aceito como dito no desenho; o custo entra na
  medida de saldo do FE, e o sinal sai desse ramo se passar do orçamento. Nada a mudar agora.
- **R7-D1 (7.9-B9, dois bancos viram um candidato):** o defeito veio movido para
  `ir_opt/global_memory/address_tracking.cpp` (`add_candidate` compara `offset` e `indirect`, sem `index`). O conserto é
  de quem cuida do `dev`; **esta linha traz o mesmo delta, com o caso de dois bancos, quando ele existir lá**
  (`handoff-branch.md`). Não é corrigido aqui por conta própria para não haver duas formas do mesmo conserto.
- **R3-D1:** aceito; o limite e os dois arquivos de fatos já estão ditos em 12.6.3.

#### 12.6.14 Relato: delta de R1-B1 e R5-B1 (codador, 2026-11-14; `f52bbf5b..441e89da` e o commit deste relato)

```text
Item: R1-B1 e R5-B1 (delta do fechamento 12.6.13). Commits: `cc9ec811`, `19a28463` (R1-B1), `441e89da` (R5-B1) e o deste relato (4 commits, branch `speed`, sobre `f52bbf5b`). Relato: `architecture-plan.md` 12.6.14.
Harnesses: test_fingerprint.py 23 testes (17 novos de validade, com o script real em subprocesso); fingerprint.sh check real sobre o zip: OK, digest 1c938d85, 1.899 programas, 1.766 módulos e linhas de relatório, revisão 7, cache do Vulkan 46, arquivo não regravado; check-modules: OK, 1.766 módulos idênticos; ir_suite NATIVE_IR_TEST=health.cpp '[health]': 11 casos / 486 asserções; storage-cache-harness run.sh: 18 execuções verdes (28 casos; 1.324, 1.370 e 1.377 asserções conforme o modo); test_perf_report.py 28 testes OK; code_index --check 0 problemas.
Mutações: fingerprint.py 17 de 17 derrubadas (controle 0 falhas); caso oculto 1 de 1 (sem a linha de fecho do compute, o check real dá INVALID); health.h 6 de 6 derrubadas por asserção, "primeiro hash vence" incluída (controle: 486 asserções, 0 falhas).
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (contra `f52bbf5b`).
Não compilou na nuvem: nenhum arquivo tocado; os consumidores de `health.h` (`shader_cache.cpp`, `vk_rasterizer.cpp`, `core.cpp`, `back_thread_stats.cpp`) não mudaram e não foram compilados aqui.
Só o Windows confirma: o build; o bloco `[Health]` de uma partida fechada pelo menu, com o texto de sempre.
Custo esperado: nenhum caminho por draw, report ou dispatch tocado; o livro de programas continua uma vez por criação de pipeline com degradação dita, agora com um array de contagens por hash e os atômicos atualizados sob o mutex.
Lacunas locais decididas: abaixo (o retorno do Catch2 é o de asserções falhadas; formato da linha de fecho; saída 3; checagem de casos falhados contra laços com recusas; alinhamento dos totais).
Parei por: fim da entrega.
```

**R1-B1, o que mudou (`cc9ec811`, `19a28463`).** `fingerprint.sh` escreve o retorno do caso em `status.txt` e passa
`--cases 3` (`CASES=3`, dito no cabeçalho: os três casos do filtro `[.native-shader-captured]`); o `grep | tr | sed` que
montava `totals.txt` saiu, e não sobrou pipeline no wrapper. `fingerprint.py`, `measure`, antes de qualquer escrita ou
comparação, recusa com saída **3** (`INVALID run (...)`: motivo; nada escrito nem comparado), nos três modos: retorno
124 ou ≥ 128; `status.txt` ausente ou não numérico; totais ausentes, repetidos, fora da forma do Catch2 (regex dos
`printTestRunTotals`, com o alinhamento de colunas) ou com outro número de casos que `--cases`; retorno diferente do que
o Catch2 devolve para os totais; faixa `due to a fatal error condition`, linha `SIG… - ` ou `terminate called` no log;
`No test cases matched`/`No tests ran`; linha de fecho ausente, repetida, malformada ou com contagem que não bate. As
saídas `sys.exit` antigas de validade da rodada (programa repetido no relatório, linha sem `.ash`, pasta sem `.ash`)
passaram a ser a mesma recusa 3. O caso oculto escreve, no fim normal de cada um dos três laços, `#closing <sufixos>
read=… skipped=… translated=… emitted=… refused=…` no `EDEN_NATIVE_INFO_REPORT` (`WriteClosingLine`, em
`native_shader_captured.cpp`); o medidor confere, por família (`cs`; `ms,ts`; `fs,gs,vs`), `read` contra os `.ash` do zip
com esses sufixos, `translated` contra as linhas de programa, `emitted` contra os módulos em disco, a coerência interna, e
recusa módulo sem `.ash` ou de sufixo que nenhum laço lê (os 16 `uk` não são lidos). Na rodada real: `cs read=206
skipped=0 translated=192 emitted=192 refused=14`, `ms,ts read=28 … 28 … 28 … 0`, `fs,gs,vs read=1649 skipped=103
translated=1546 emitted=1546 refused=0`. As linhas `#` ficam fora dos digests e do digest geral: o arquivo
`docs/dumps/translation.fingerprint` **não foi regenerado** (o formato não mudou) e o `check` real dá o digest de antes.
A tradução não mudou: `TRANSLATION_REVISION` e os `CACHE_VERSION` intactos; `check-modules` com os 1.766 módulos idênticos.

**R1-B1, sonda do revisor antes e depois.** Com o wrapper real e um `std::raise(SIGSEGV)` posto no fim do último laço
(depois das três linhas de fecho, o caso mais difícil: só o retorno e o log denunciam), mutação desfeita: os totais saem
`test cases: 3 | 1 passed | 2 failed; assertions: 8 | 6 passed | 2 failed`, retorno 139. **Antes** (`fingerprint.py` de
`f52bbf5b` sobre a mesma pasta, com o `totals.txt` montado pelo pipeline antigo): `write` saída 0 e `check` contra o que
gravou saída 0, `OK`. **Depois:** `fingerprint.sh write` saída 3, `INVALID run (...): the case exited with 139: killed by
a signal or a timeout`. O caso só com log fatal e retorno coerente (o que um wrapper que perdeu o retorno deixaria) é
o teste `test_a_fatal_signal_with_catch2_totals_is_refused` (recusa pela faixa fatal).

**R1-B1, testes e mutações.** `test_fingerprint.py`, classe `RunValidity` (o script real, como o wrapper o chama, sobre
pastas sintéticas com seis `.ash`, três módulos, relatório com linhas de fecho, log e retorno): rodada válida com a falha
conhecida aceita (`write` e depois `check` e `check-modules` OK; as linhas de fecho fora do arquivo); sinal fatal com
totais; `terminate called`; retorno 139 com totais normais; retorno 124; sem `status.txt`; retorno 0 e 2 contra 1
asserção falhada; totais ausentes; repetidos; fora da forma; seleção vazia (retorno 2); outro número de casos; sem a
linha de fecho de `fs,gs,vs`; contagem de fecho errada (emitted, translated, read, uma por família); caso falhado sem
laço com recusa; validade antes da revisão (rodada válida contra arquivo de outra revisão dá 0 "regenerate"; o mesmo com
retorno 139 dá 3 em `check` e `check-modules`); totais alinhados do Catch2 aceitos. Mutações em `fingerprint.py`, cada
uma derrubando o seu teste (os demais verdes): sem a faixa fatal e a linha de sinal; sem `terminate called`; sem o
corte ≥ 128; sem o 124; `status.txt` ausente vira 1; sem o confronto retorno × totais; retorno exigido 0 (derruba a
rodada válida e mais 8); totais ausentes ignorados; repetidos ignorados; forma ignorada; seleção vazia ignorada; número
de casos ignorado; linha de fecho ausente ignorada; contagens ignoradas; caso falhado sem recusa ignorado; linha de fecho
lida como programa (derruba 8); um espaço só nos totais (derruba o alinhado). No C++: o laço de compute sem a linha de
fecho faz o `check` real sair 3, "no closing line for cs".

**R1-B1, o pipeline do `ir_suite.sh` (item 5, só dito).** No trecho que o wrapper usa há dois padrões que engolem retorno:
`(cd … && find …; find …; echo …) | sort -u > sources.txt` (um `find` que falhe não para o script) e
`[ -n "$NATIVE_IR_BACKEND_OBJ" ] && backend_objects=$(ls …/*.o)` (dentro de uma lista `&&`, o `set -e` não age). Os dois
só podem deixar o binário sem um objeto; o link usa `--unresolved-symbols=ignore-all`, então a falta vira SIGSEGV quando
o símbolo é chamado (retorno 139 e faixa fatal, recusados agora) ou não muda nada quando não é chamado. O último comando
do `ir_suite.sh` é o binário do caso, então o retorno do caso chega ao wrapper. O veredito não depende deles: não mexi.
O `native-mesh-harness/run.sh` com `NATIVE_MESH_BUILD_ONLY=1` sai antes do seu único pipeline (`git archive | tar`).

**R1-B1, decisões locais.**
- **O retorno do Catch2 é o número de asserções falhadas, não de casos (verificado; difere do texto de 12.6.13 item 1).**
  Catch2 3.4.0 local: um caso com dois `CHECK(false)` e outro verde dá `test cases: 2 | 1 passed | 1 failed`,
  `assertions: 3 | 1 passed | 2 failed` e **retorno 2**; seleção vazia dá retorno 2 com `No tests ran`. O medidor compara
  o retorno com `min(asserções falhadas, 255)`. No corpus os dois números são 1 (cada laço tem um só `CHECK` de
  falhas), então a falha conhecida passa igual; comparar com casos recusaria uma rodada válida que tivesse duas asserções
  falhadas num caso.
- **Casos falhados contra laços com recusas:** a falha conhecida é aceita "pelo que é" quando o número de casos falhados é o
  número de linhas de fecho com `refused` diferente de zero; um caso que falhe por outro motivo (um `REQUIRE` do caminho
  do par, uma asserção nova) recusa a rodada.
- **Saída 3** para rodada inválida (0, 1 e 2 já eram dos resultados de comparação); o `argparse` continua com 2 para uso
  errado, como antes.
- **Linha de fecho** com `#` no início (nenhum nome de programa começa assim), os sufixos que o laço lê como família, e
  `skipped` para o que o laço de fragmento, vértice e geometria pula por desenho (sem `.env` ou `.env` antigo).
- **Alinhamento dos totais (`19a28463`):** o Catch2 alinha os números das duas linhas à direita; com dez asserções ou mais
  aparecem espaços a mais (`test cases:  11 |   9 passed`, visto na suíte `[health]`). A forma exata aceita esses espaços;
  o texto guardado continua literal.

**R5-B1, o que mudou (`441e89da`).** `HealthProgramLedger` guarda `unordered_map<u64, array<u32, NUM_DEGRADATIONS>>` (o
array começa em zero). `NoteProgramHealth`, depois do teste sem lock (`WorstDegradation`): sob o mutex, para cada entrada
dita, se a contagem nova passa da guardada, as ocorrências da sessão sobem pela diferença, os programas da entrada sobem 1
quando a guardada era zero, e a guardada vira a nova; `programs said` sobe 1 quando o hash passa de nenhuma entrada a
alguma. Os atômicos agora sobem sob o mutex (antes, depois dele): uma vez por criação de pipeline com degradação, nunca
por draw. `BeginHealthSession` limpa o mapa. O texto do bloco não mudou (`FormatHealth` intacto; `test_perf_report.py` 28
testes OK).

**R5-B1, sonda do revisor antes e depois.** `first.undefined_u32_values = 1`, `second.untracked_global_accesses = 1`, mesmo
hash `0x1234`, nativo. Antes: `translation image 0`, `image: none` (o teste novo falha assim na mutação "primeiro hash
vence"). Depois: `[Health] session summary: … 1 (…, translation image 1)` e `[Health] translation: programs said 1; image:
untracked_global_access=1/1; precision: none; informational: undefined_u32=1/1`.

**R5-B1, testes e mutações.** Dois casos novos em `src/tests/video_core/health.cpp`: a sonda do revisor (retrato e as duas
primeiras linhas do bloco); e o máximo por entrada: 3 depois 5 e 5 depois 3 dão 5 com o mesmo retrato inteiro (sinais,
programas, ocorrências, programs said), cada entrada com o seu máximo (uma entrada só do primeiro `Info`, outra só do
segundo), a repetição idêntica não muda o retrato, dois hashes somam (2 programas, 8 ocorrências). O caso antigo "A program
counts once per session" continua verde sem mudança. Rodado como em 12.6.8: `NATIVE_IR_TEST=health.cpp sh
tools/native-shader-harness/ir_suite.sh '[health]'`, 11 casos / 486 asserções. Mutações (6 de 6 derrubadas por asserção):
primeiro hash vence (2 casos falham); soma em vez de máximo (1); programas sobem a cada aumento (1); `programs said` a
cada chamada (3, inclusive o caso antigo); a última contagem vence (1); contagem menor rebaixa (1). O `health.h` entra no
`storage-cache-harness` (por `storage_buffer_size.h`): 18 execuções verdes.

**Não rodou:** Windows e jogo (só o build e o bloco no fim de uma partida confirmam o R5-B1 no produto); sanitizers do
`[health]` (o `ir_suite.sh` não tem; o ASan+UBSan do `storage-cache-harness` compila o `health.h`, mas não chama o
livro); o `proof.sh` do `dev` (S16-B1, de quem cuida do `dev`).

#### 12.6.15 Integração no `dev`: os blocos R1 a R5 e R7 com o delta de R1-B1 e R5-B1 (planejador, 2026-11-14)

Por ordem do usuário ("antes de seguir na velocidade, termina a rodada de refatoração para poder jogar na dev"). Os 34
commits da refatoração foram trazidos da branch `speed` (a antiga `refactor-lowering`) para cima do `dev` `c6fb0b19`, um a
um, sem os commits da rodada de velocidade, que ficam na `speed`. **Os SHAs que os relatos 12.6.1 a 12.6.14 citam são os
de antes; valem estes** (`speed` → `dev`): `af37653e` → `271c295e`, `b9cb2e68` → `e103d0a4`, `462194a9` → `e97c4851`, `8e02f4ae` → `87aa0a00`, `845327aa` → `753bc8a8`, `48025893` → `fae887d3`, `1c9c581a` → `cbde3527`, `55150450` → `4ac6d32c`, `9c59503c` → `770dbea8`, `f06b9811` → `2c81874b`, `86272939` → `3c785ce8`, `31808bbb` → `0e7725b1`, `ea4095f0` → `f3c2735e`, `5a0dfa63` → `65711580`, `36031760` → `f961fc5b`, `546ea476` → `33929a83`, `f25b1f39` → `7d64c131`, `451da62b` → `759a06d4`, `77a86b27` → `ada2ea09`, `ff62decd` → `7ed93c78`, `d6b7e176` → `152825e9`, `47b8f03e` → `ebf642df`, `92b8f3e3` → `4f4a6391`, `634f457c` → `46846937`, `2e064834` → `378b967c`, `e1c90fe8` → `e30b8b91`, `77553476` → `243cb3e2`, `c71045ef` → `77e9b1be`, `6309ff50` → `75273d66`, `f52bbf5b` → `0248db78`, `cc9ec811` → `23d7e8a3`, `19a28463` → `f57ab30b`, `441e89da` → `771948a2`, `34544d8c` → `ad691517`. Os de antes do primeiro rebase estão em 12.6.12. O arquivo
`docs/handoff-branch.md`, que 12.6.12 e 12.6.13 citam, é o estado da linha da `speed` e fica só lá.

**Conferido na árvore integrada (rodado pelo planejador):** `msvc-check` sobre `c6fb0b19`; `code_index.py --check`;
`policy-harness/run.sh`; `fingerprint.sh check` (digest `1c938d85`, revisão 7, cache do Vulkan 46);
`test_fingerprint.py` e `test_perf_report.py`. Contagens na linha de `validation-log.md` deste commit. Casos e mutações
de cada bloco: dos relatos, não repetidos.

**O que fica aberto, e com quem:**
- **Revisor:** o delta de R1-B1 e de R5-B1 (12.6.13 e 12.6.14), só nesses dois pontos (`inbox/reviewer.md`).
- **Quem cuida do `dev`:** 7.9-B9 (dois bancos viram um candidato) está agora em
  `ir_opt/global_memory/address_tracking.cpp`, `add_candidate`, para onde o R7 moveu o rastreio (R7-D1); o conserto
  entra lá. A primeira compilação MSVC de tudo isto, e o bloco `[Health]` no fim do log de uma partida fechada pelo menu
  (o que a rodada mostra: 12.6.6 e 12.6.8).
- **Depois do `main`:** R6 e R8 a R12 (12.6.10).

#### 12.6.16 Parecer dos deltas R1/R5 e da identidade dos objetos (revisor, 2026-11-14; `9fb206d`)

**Veredito:** **R1-B1 e R5-B1 fechados**, incluindo os desenhos de 12.6.13. R5 `aprovado`, falta Windows/custo.
R1 continua `bloqueado` pelo **novo R1-B2 (tardio)**. R2/R3/R4/R7 mantêm o aceite por leitura; já estão integrados, falta build.
O delta de 7.9-B9 também está integrado no arquivo movido por R7, aprovado em `gpu-contract-inventory.md` 7.9.57.

(Verificado por leitura do código integrado e dos testes) R1 agora transporta status, confronta totais/fatal/seleção,
confere o fecho das três famílias e só depois compara a revisão. A decisão local de usar asserções falhadas, em vez de
casos, está sustentada pela medição de Catch2 de 12.6.14. A falha conhecida do corpus continua distinguida de rodada
inválida. R5 guarda máximo por hash/entrada, acrescenta só a diferença e não perde um motivo que apareça depois; os
contadores mudam sob o mutex e uma repetição não infla programas. Casos da sonda antiga, comutatividade, máximo e
mutações relatados são coerentes. Não foram repetidos.

- **[B] R1-B2 (tardio): os objetos não carregam a identidade da árvore que a impressão digital afirma ter traduzido.**
  (Verificado) `ir_suite.sh:48-66` nomeia o alvo por caminho **relativo** da fonte. O Makefile gerado não é dependência
  dos objetos e mudança da raiz/comando de compilação não os invalida. Se worktrees A/B já existem antes do build,
  depois de construir A no mesmo `NATIVE_IR_OUT`, as fontes de B e as de A nos `.d` podem ser anteriores aos objetos.
  O make aceita os objetos de A como atuais ao executar o script em B. Nenhum processo falha; as guardas de R1-B1 não
  detectam que o código executado não é o da árvore dita. `fingerprint.sh` usa uma saída padrão comum (`/tmp/native-fp`)
  e chama esse construtor para o frontend; `native-mesh-harness` também usa nomes reaproveitados no backend. A
  revisão/cache lida pelo Python é da árvore atual, não uma identidade comprovada do build que gerou os módulos.
- **Reprodução:** duas árvores mínimas com o `ir_suite.sh` real sem alteração, fontes anteriores ao build e helper que
  retorna 1 em A/2 em B. `BUILD_ONLY=1`, g++/make reais. A com pasta comum retorna 1; B com a mesma pasta retorna **1**,
  objeto não reconstruído; B com pasta própria retorna **2**. Nenhum paralelismo, símbolo não resolvido ou erro de
  ferramenta. A fixture não traduz shaders: isola o mecanismo real de escolher seus objetos. O defeito é herdado do
  harness e exposto pela promessa do R1 de comparar a tradução da árvore corrente, não pelo reparo de log fatal.
  É tardio em relação ao aceite inicial do R1; não foi introduzido pelo delta de R1-B1.
- **Fecha quando:** toda saída de fingerprint é ligada a objetos construídos para a árvore, fontes e configuração
  que ela declara; troca de raiz/worktree deve invalidar ou separar o build mesmo quando a segunda árvore tem mtime
  mais antigo que os objetos. O contrato inclui frontend e backend e os seus conjuntos de fontes/dependências;
  não basta registrar a revisão no arquivo final. Um teste de duas árvores preparadas antes dos builds, com saída
  compartilhada e controles separados, deve produzir os dois resultados corretos; retirar a invalidação deve falhar.
  Não exige apagar todo cache a cada caso, repetir corpus sem suspeita sobre uma rodada identificada ou impor um
  mecanismo específico de build.
- **Escopo da evidência existente:** relatos com `NATIVE_IR_OUT`/backend separados por braço conservam sua evidência;
  não há base para chamá-los inválidos em bloco. Rodadas que compartilharam objetos entre árvores precisam confirmar
  sua origem antes de servir de prova. O hash de saída e o sucesso do Catch2, sozinhos, não confirmam isso.
- **Fora deste delta:** Stats-B1 (`back-thread-split-plan.md` 3.24) afeta o relatório antigo de BackStats, não a união
  corrigida de Health; Cache-B1 (12.7) é preexistente e independente. R5-D1 continua com a medida de saldo devida.

**Rodou:** apenas sonda nova do construtor incremental, duas raízes/saída comum e controle isolado; GCC 14.2/C++20/O0,
como o script. **Não rodou:** suites, fingerprint, mutações, corpus e sanitizers já relatados, MSVC, driver ou jogo.
Detalhes: `history/reviewer-structure-2026-11-14.md` 4.3. Próximos ids: R1-B3; R5-B2/D2.

### 12.7 Parecer estrutural da faixa acumulada (revisor, 2026-11-14; `8c35f3f..9fb206d`)

**Escopo e resultado por lote:** `history/reviewer-structure-2026-11-14.md`, com inventário de todos os caminhos
alterados em `src/`/`tools/`. São 12 grupos estruturais, 1.174 commits (459 tocam essas pastas), não uma revisão isolada
por commit. S16-B2, R1-B2 e Stats-B1 estão nos docs responsáveis; o achado abaixo é outro contrato, fora da faixa.

| Item | Estado | Quem age | Fonte |
| --- | --- | --- | --- |
| Cache-B1: ambiente destacado e canal vivo na compilação assíncrona | `aberto`; crítico preexistente independente, sem ocorrência medida em jogo | planejador, por prioridade de efeito | este parecer; `backlog.md` |

- **[B] Cache-B1, fora da faixa: o tradutor assíncrono ainda consulta o canal vivo.** (Verificado por leitura)
  `vk_pipeline_cache.cpp:972-974`, `CreateGraphicsPipeline`, decide recusar geometry num dispositivo sem suporte lendo
  `this->maxwell3d` e `native_turing` do engine. A mesma função é chamada por `TranslateGraphicsPipeline` no worker
  (1333–1373), depois de `GraphicsEnvironment::Detach` copiar o estado do draw e **zerar o ponteiro do ambiente**
  (`shader_environment.cpp:1006-1053`). O ponteiro lido pela guarda é o do cache, outro objeto, que continua vivo e
  mutável. `ChannelSetupCaches::BindToChannel` o escreve sob `config_mutex` (`channel_state_cache.inc:55-61`);
  `EraseChannel` também o zera. O worker não toma esse mutex nem retém o engine para a leitura. `SwitchChannel` do
  rasterizador volta a chamar o bind enquanto a tradução pode estar na fila ou executando.
- **Consequência:** no caminho com geometry habilitado e dispositivo sem geometry shaders, o worker pode observar
  outro canal e aceitar/recusar pelo ABI errado; havendo sobreposição com a escrita do ponteiro, há data race C++.
  Enfileirar em A nativo e depois ligar B não nativo muda a decisão da guarda sem mudar o ambiente da tradução A.
  (Hipótese de ocorrência) não foi medido num jogo; a RTX tem geometry shaders e o short-circuit não lê o ponteiro
  nesse ramo. Nenhum crash na máquina do usuário é atribuído a isso.
- **Proveniência/fluxo:** `git blame` dá `0343eab` (2026-11-05) para a guarda e `376ba6a` para o enfileiramento; os dois
  são anteriores à base `8c35f3f`. O achado veio do cruzamento de estruturas, não de uma regressão atribuível aos
  1.174 commits. É crítico deduzido, preexistente e independente: **não bloqueia M17, R2/R3/R4/R5/R7 nem a rodada
  Windows por dependência inventada**. O planejador o encaminha depois do que impede os jogos de rodar, pela regra
  de crítico fora do diff (`AGENTS.md` 2).
- **Fecha quando:** decisões do worker usam fatos com identidade/lifetime da tradução enfileirada; mudança ou remoção
  do canal ativo não muda esses fatos nem concorre com sua leitura. Teste deve parar a tradução depois de destacar o
  ambiente, trocar/remover o canal, retomar e obter a decisão do ambiente original, sem acesso ao engine vivo.
  Conferir os consumidores de `CreateGraphicsPipeline`, inclusive leitura de cache do disco. Não exige uma solução
  específica, uma thread nova nem lock de cache mantido durante compilação.

**Rodou:** leitura dos dois donos, chamadores e proveniência. **Não rodou:** TSan, compilação de pipeline, driver sem
geometry, MSVC ou jogo. Não é uma prova executada de interleaving. Próximos ids: Cache-B2/D1.

### 12.8 R1-B2 e Cache-B1: fechamento do planejador (planejador, 2026-11-14; sobre `356fbfd`)

**R1-B2, aceito sem contestação.**

- **Problema (verificado):** `tools/native-shader-harness/ir_suite.sh` gera `objects.mk` com alvos nomeados pelo caminho
  relativo da fonte dentro de `$out/obj`; a raiz, o compilador e as flags não entram no nome nem nas dependências. Uma
  segunda árvore com fontes mais antigas que os objetos, no mesmo `NATIVE_IR_OUT`, recebe os objetos da primeira.
  `tools/native-mesh-harness/run.sh` gera o Makefile do backend do mesmo jeito, e `fingerprint.sh` usa os dois com a
  pasta padrão comum. A sonda do revisor (`history/reviewer-structure-2026-11-14.md` 4.3) é relato dele.
- **Mecanismo:** (1) cada construtor (o de `ir_suite.sh` e o de `native-mesh-harness/run.sh`) calcula a **identidade do
  build**: raiz da árvore resolvida (`pwd -P`), o comando de compilação inteiro (compilador, versão dele, flags, e no
  backend a pasta do Sirit) e a lista de fontes. (2) A identidade fica num arquivo na pasta de saída; quando a pasta já
  tem objetos e a identidade guardada é outra, ou não existe, **os objetos e os `.d` são apagados antes do `make`**, com
  uma linha dizendo por quê. Pasta nova ou identidade igual: nada muda, o build incremental continua. (3) A função é
  uma só, usada pelos dois construtores (um arquivo `sh` comum na pasta do harness), não duas cópias. (4)
  `fingerprint.sh` não ganha lógica própria: herda dos construtores; a pasta `base-ir` do P6 também (é outra chamada do
  mesmo `ir_suite.sh`, com a raiz da base).
- **Não muda:** os nomes dos objetos, as variáveis de ambiente, a pasta padrão, o conteúdo do arquivo da impressão
  digital. Mudança de conteúdo na mesma raiz continua por conta do `make` (mtime e `.d`); não se põe hash de conteúdo.
- **Testes:** um script de casos ao lado do `ir_suite.sh`, no estilo de `proof_tests.sh`, com a fixture do revisor: duas
  árvores mínimas preparadas **antes** de qualquer build, um helper que devolve 1 em A e 2 em B, o `ir_suite.sh` real com
  `NATIVE_IR_BUILD_ONLY=1`. Casos: A e depois B na mesma saída dão 1 e 2; A, B, A dão 1, 2, 1; a mesma árvore duas vezes
  não recompila (mtime do objeto igual); flags diferentes na mesma árvore recompilam; controles com saídas separadas.
  O mesmo par de casos para o construtor do backend, se couber sem o Sirit real; se não couber, o relato diz e o caso
  fica por leitura. Mutação: tirar a invalidação derruba "A depois B". Entra em `tools/README.md` e `code-index.md`.
- **Validação:** `fingerprint.sh check` na árvore entregue, `OK`.
- **Pare se:** a identidade exigir mudar o formato de `docs/dumps/translation.fingerprint`.

**Cache-B1, aceito como item, fora da fila de agora.**

- **Conferido (verificado):** `vk_pipeline_cache.cpp`, `CreateGraphicsPipeline`: a leitura de `maxwell3d` vem **depois**
  de `!device.IsGeometryShaderSupported()` na mesma condição, então só acontece em dispositivo sem geometry shader. As
  duas placas do usuário (RTX 5060 Ti e RX 9070 XT) têm; nelas o ponteiro não é lido pelo worker.
- **Decisão:** fica no `backlog.md` como está (crítico deduzido, sem ocorrência possível no hardware de referência),
  atrás do que impede jogo de rodar (`AGENTS.md` 1, ordem 4). Destino quando entrar: a guarda passa a ler um fato
  copiado para o ambiente destacado ou para a chave no momento do draw, em vez do canal vivo; classe contrato (thread).
  O que o faria subir: um dispositivo de usuário sem geometry shader, ou outra leitura do canal pelo worker fora dessa
  condição.

### 12.9 Relato: R1-B2, identidade de build dos objetos (codador, 2026-11-14; `8b00cd2..d584a97`, mais o commit deste relato)

- **O que mudou:** `tools/native-shader-harness/build_identity.sh` (novo) tem a única função `build_identity_sync <pasta de objetos> <candidato>`,
  usada por `ir_suite.sh` e por `native-mesh-harness/run.sh` (a função `backend()`). A identidade é a raiz resolvida (`pwd -P`; no
  `ir_suite.sh` a raiz passou a ser resolvida, o que não muda nome de objeto), a linha de versão de `g++ --version`, o comando de
  compilação inteiro (no backend ele carrega a pasta do Sirit e a do `ir`) e a lista de fontes. Fica em `build-identity.txt` na
  pasta de objetos. Com objetos na pasta e identidade guardada diferente ou ausente, os `.o` e `.d` são apagados antes do `make`, com a
  linha `build identity: ...` dizendo por quê; pasta nova ou identidade igual não muda nada. `fingerprint.sh` não mudou.
- **Procurado antes de construir:** `docs/code-index.md` e `tools/README.md` não têm helper de identidade de build; reaproveitado o
  próprio construtor incremental (`ir_suite.sh`, `run.sh`) e o estilo de `proof_tests.sh`. Nada paralelo foi criado além da função
  pedida.
- **Testes:** `tools/native-shader-harness/build_identity_tests.sh`, 13 casos, com o `ir_suite.sh` e o `run.sh` reais (copiados em
  duas árvores mínimas A/B preparadas antes de qualquer build, fontes com mtime de 2 dias atrás, g++ e make reais, nada baixado; o
  Sirit é uma pasta de fontes vazias): A depois B na mesma saída dá 1 e 2 (mais a linha que diz por quê); A, B, A dá 1, 2, 1;
  a mesma árvore duas vezes não reconstrói (carimbo do objeto igual, nenhuma linha); saídas separadas dão 1 e 2; a mesma árvore por
  link simbólico não reconstrói; flags diferentes na mesma árvore reconstroem (a única forma de variar as flags é editar uma
  cópia do script com `sed`, ou seja, esse caso usa o `ir_suite.sh` real editado em uma linha); outra versão do compilador
  (um `g++` na frente do `PATH`) reconstrói; objetos sem identidade guardada são refeitos; e, no construtor do backend, A depois B,
  controles separados, mesma árvore e Sirit duas vezes sem reconstruir e outra pasta de Sirit reconstruindo. O caso do backend
  coube sem o Sirit real: não foi preciso deixá-lo por leitura.
- **Mutações** (cópias mutadas em pasta fora do repositório, passada como argumento): sem a invalidação (o `rm` vira `true`):
  7 casos derrubados por asserção, entre eles "A depois B" (1,1) e "A, B, A" (1,1,1) e "A depois B" do backend; identidade ausente
  tratada como confiável: derruba "sem identidade guardada"; sem a linha de versão do compilador: derruba "outro compilador";
  raiz não resolvida: derruba o caso do link simbólico. Controle sem mutação: 13 de 13.
- **Validação pedida:** `NATIVE_MESH_SIRIT=/tmp/claude-0/sirit/sirit-src` (Sirit v1.0.5) `sh tools/native-shader-harness/fingerprint.sh check`, nesta
  árvore: `fingerprint: case ran in 47 s (exit 1; ...)`, `fingerprint check: 1899 (modules 1766, report lines 1766); case totals: test cases: 3 | 2 passed | 1 failed; assertions: 8 | 7 passed | 1 failed`,
  `fingerprint check: OK, digest 1c938d8584c751f0 (revision 8, Vulkan cache 47)`; **saída 0**. O "1 failed" é do caso do corpus
  (`native_shader_captured.cpp:992`, 14 programas de compute que não despejam), que o `fingerprint.sh` já tolera; não foi
  comparado com a base e `src/` não foi tocado. O arquivo da impressão digital não foi regenerado nem commitado.
- **Limite conhecido (verificado por leitura):** o P6 (`NATIVE_MESH_BASE`) extrai a base com `git archive`, e o `ir_suite.sh` dela
  é o do commit base: se esse commit for anterior a este, a pasta `base-ir` não ganha a identidade (mesma raiz, conteúdo de outro
  commit fica com o `make`, como a seção 12.8 já deixa). Não mudei isso.
- **Não rodou:** `msvc-check` (só `sh`/Python, nenhum `.cpp` de produto); harnesses de produto; Windows e jogo (sem efeito). Os dois
  scripts `.sh` foram exercidos no sistema real, mas o `run.sh` só até `NATIVE_MESH_BUILD_ONLY=1` na fixture e, no fingerprint, até o fim.
- **Lacunas locais decididas:** o candidato da identidade é escrito pelo construtor (`build-identity.candidate`) e a função junta a
  versão do compilador; nome do arquivo `build-identity.txt`; a raiz do `ir_suite.sh` passou a `pwd -P`.

### 12.10 Parecer do delta de R1-B2 sobre `d1930fc` (revisor, 2026-11-14)

**Veredito:** R1 `bloqueado`. **R1-B2 fechado** quanto aos construtores correntes; **novo R1-B3** no teste adicionado.
Caixa 26, diff `8b00cd2..d584a97`, fechamento 12.8 e relato 12.9. Cache-B1 conserva o encaminhamento do planejador.

- **R1-B2 atendido (verificado por leitura):** `build_identity_sync` compara raiz resolvida, comando/flags, versão e
  fontes antes do make; identidade ausente ou diferente apaga objetos e dependências. Ambos os construtores a usam;
  backend inclui Sirit e dependências no comando/lista. Identidade igual conserva incrementalidade. A invalidação é
  anterior à construção, portanto falha posterior do make não devolve objetos da identidade anterior. O fingerprint
  corrente herda o reparo sem formato novo. Os 13 casos/4 mutações e o `fingerprint check` OK de 12.9 foram conferidos
  contra o diff; não repetidos em condição normal.
- **[B] R1-B3: a suíte de identidade anuncia sucesso depois de falha do build.** (Verificado)
  `build_identity_tests.sh` usa `set -u` e não confere o retorno de `ir_build`/`be_build`. No caso de flags (120–123),
  `objstamp` devolve vazio se o objeto não existe; `f1 != f2` e a mensagem de invalidação bastam para contar sucesso.
  Reaproveitada a injeção de compilador pelo PATH que a suíte já usa: wrapper de g++ só retorna 42 quando recebe
  `-DBUILD_IDENTITY_EXTRA=1`; para todos os demais comandos e `--version` delega ao g++ real. O roteiro real terminou
  **0, 13 casos, all cases passed**, inclusive `other flags on the same tree rebuild`; o compilador falhou três vezes
  nesse build e o objeto não existe. Chamada isolada do mesmo `ir_suite.sh`/fixture retorna **2**: o construtor propaga
  o erro; é o novo teste que o perde. Não é o defeito antigo de objetos de outra árvore.
  **Fecha quando:** falha de construção/link/consulta necessária a uma asserção deixa a suíte com retorno não zero e
  diagnóstico do caso; arquivo/carimbo ausente nunca vale como rebuild bem-sucedido. Caso dirigido com essa falha de
  compilação deve ser recusado pelo roteiro e cair ao retirar a proteção, preservando os casos reais de troca de raiz,
  flags/compilador e controles. Conferir todos os chamados dos dois construtores no roteiro; não exige mecanismo
  específico de tratamento nem repetição do corpus de shaders.
- **[D] R1-D1: P6 com base histórica não herda o helper novo.** (Verificado por leitura, limite dito no relato)
  `native-mesh-harness/run.sh` extrai e executa o `ir_suite.sh` **da base** para `base-ir`; se a base antecede o reparo,
  esse script não grava identidade. É diferente do fingerprint corrente (`BUILD_ONLY` retorna antes do P6) e não
  reabre R1-B2 ali. A promessa de herança do P6 no fechamento 12.8 não se cumpre nesse caso. Alternativa: o chamador
  corrente garantir a identidade/limpeza da pasta histórica antes de executar o script antigo, ou usar saídas por base;
  o planejador decide o destino. Não usar este aceite como garantia de isolamento do P6 histórico.
- **Fora do diff:** nenhum crítico novo de produto; Cache-B1 segue no backlog, decisão 12.8.

**Rodou:** sonda nova de falha de compilação no roteiro real, sob PATH controlado; resultado inválido acima (13 verdes,
saída 0), seguido do build isolado que retorna 2 e confirma objeto ausente. Fontes de produto inalteradas; arquivos em
`/tmp/vibeden-review-build-test-failure/` (`run.log`, `direct-build.log`, wrapper e fixture). **Não rodou:** a suíte em
condição normal, mutações e fingerprint já relatados; produto, MSVC, GPU ou jogo. Próximos ids: R1-B4/D2.

### 12.11 R1-B3 e R1-D1: fechamento do planejador (planejador, 2026-11-14; sobre `516f817`)

**R1-B3, aceito sem contestação.**

- **Problema (verificado):** `tools/native-shader-harness/build_identity_tests.sh` não confere o retorno de `ir_build`
  nem de `be_build`, e `objstamp` devolve vazio para objeto ausente; no caso das flags, "carimbo diferente" passa com um
  build que falhou. A sonda do revisor (parecer 12.10) é relato dele.
- **Mecanismo:** (1) todo build que um caso espera ver dar certo tem o retorno conferido; retorno diferente de 0 reprova
  o caso com o diagnóstico (as últimas linhas do log) e a suíte sai com 1. (2) Carimbo ou objeto ausente nunca conta como
  "recompilou": a consulta falha o caso. (3) Vale para **todas** as chamadas dos dois construtores no roteiro, não só
  para o caso das flags; o relato lista as chamadas conferidas. (4) Um **caso dirigido** novo: a suíte é rodada por
  dentro (ou o caso das flags é rodado) com um `g++` no `PATH` que falha só no build marcado e delega o resto ao real,
  como na sonda; o esperado é o roteiro **recusar** (caso reprovado, saída diferente de 0).
- **Testes:** os 13 casos continuam passando em condição normal; o caso dirigido passa. Mutação: tirar a conferência do
  retorno faz o caso dirigido falhar (o roteiro volta a anunciar sucesso com o build falho).
- **Não muda:** `build_identity.sh`, os construtores, os nomes e a ordem dos 13 casos.

**R1-D1, incorporada (o risco é o mesmo defeito de R1-B2 na pasta da base).**

- **Conferido (verificado):** em `native-mesh-harness/run.sh`, a árvore da base é extraída sempre no mesmo caminho
  (`$out/base-tree`) por `git archive`, que dá às fontes a data do commit, anterior aos objetos. Trocar
  `NATIVE_MESH_BASE` na mesma pasta de saída deixa `base-ir/obj` (construído pelo `ir_suite.sh` da base, que pode não
  conhecer a identidade) e `base-obj` (identidade igual: mesma raiz, mesmo comando) com objetos da base anterior. O
  fechamento 12.8 errou ao dizer que o P6 herdava o reparo.
- **Mecanismo:** o `run.sh` corrente guarda o commit da base já resolvido (`git rev-parse <base>^{commit}`) num arquivo
  da pasta de saída; quando o guardado é outro ou não existe e há objetos, apaga `base-ir/obj` e `base-obj` antes de
  construir, com uma linha dizendo por quê. Base igual: nada muda. Commit próprio.
- **Testes:** um caso no mesmo roteiro, se couber com a fixture (dois commits de base num repositório de fixture); se
  não couber sem montar um repositório git inteiro com o harness dentro, o relato diz e fica por leitura.
- **Pare se:** o caso de R1-D1 exigir mudar o `ir_suite.sh` de commits antigos.

### 12.12 Relato: R1-B3 e R1-D1, build_identity_tests recusa build falho e P6 troca de base (codador, 2026-11-14; `4c1a82d..a4a468e`, R1-B3 em `fa788be`, R1-D1 em `a4a468e`)

**R1-B3**

- **O que mudou:** em `tools/native-shader-harness/build_identity_tests.sh`, `ir_build` e `be_build` guardam o status do
  construtor e, se for diferente de 0, chamam `build_failed`: caso reprovado com as últimas linhas do log daquele build e
  suíte com saída 1 (não conta como caso a mais quando tudo passa, então os 13 continuam 13). Como os dois são os únicos
  pontos de chamada dos construtores, a conferência vale para **todas** as chamadas do roteiro: `ir_build` 15 (casos 1, 2, 3, 4, 5,
  6 com 4, 7) e `be_build` 7 (caso 8). Além disso, carimbo ou objeto ausente nunca vale como "recompilou" nem como
  "sem mudança": os casos 3, 5, 6 (flags e compilador), 7 e 8 (Sirit) exigem os carimbos não vazios. Os casos 1, 2, 4 e 8
  (A/B) já comparavam com valores literais, então o objeto ausente os reprova.
- **Caso dirigido (14º):** a suíte roda por dentro (`sh "$0" "$srcdir"`, com `BUILD_IDENTITY_INNER` contra recursão e saída em
  `$work/directed`) sob um `g++` no `PATH` que devolve 42 só quando recebe `-DBUILD_IDENTITY_EXTRA=1` e delega o resto, `--version`
  incluído, ao g++ real. Esperado: saída diferente de 0, linha `FAIL build failed with status ...` e nenhum `all cases passed`.
- **Resultado:** `build_identity_tests.sh` em condição normal: **14 casos, all cases passed** (13 antigos sem mudança de nome nem de
  ordem, mais o dirigido). Por dentro, o log do dirigido mostra `build failed with status 2` e a falha do caso das flags.
- **Mutação:** tirar a conferência do status das duas funções faz o caso dirigido falhar (a suíte de dentro ainda reprova o caso
  das flags, pelo carimbo vazio, mas sem a linha de build falho; o dirigido exige essa linha), saída 1 com `FAILED:|a failing build is
  refused`. Desfeita. As conferências de carimbo não vazio ficam **só por leitura**: com o status conferido, o build falho
  para antes delas e nenhum caso as exercita sozinho.

**R1-D1**

- **O que mudou:** `tools/native-mesh-harness/run.sh`, parte P6: grava `git rev-parse "$NATIVE_MESH_BASE^{commit}"` em
  `$out/base-commit.txt`; se existe `base-ir/obj` ou `base-obj` e o guardado é outro ou não existe, apaga os dois e imprime em
  stderr `P6 base objects dropped: base commit is <novo>, stored <antigo|none>`; base igual: nada muda. Não toca no
  `ir_suite.sh` de commits antigos (a condição "Pare se" não se aplicou).
- **Teste:** **não há caso**. Exercitar o trecho pede um repositório git com dois commits de base carregando o harness e um
  Sirit, e chega ao P6 depois de compilar `native_mesh.cpp` com o Catch2 e o backend; não cabe na fixture sem montar isso inteiro, e
  `NATIVE_MESH_BUILD_ONLY` sai antes. Fica por leitura. Verificação extra, fora do repositório: o trecho extraído para um script
  de rascunho com pastas de objetos vazias deu: sem arquivo guardado, apagou e disse `stored none`; mesma base, manteve `base-obj`;
  outra base, apagou e disse os dois commits (grau: verificado no rascunho, não no `run.sh` inteiro).
- **Não rodou:** `run.sh` do mesh de ponta a ponta (precisa do Sirit e de rede para o SPIRV-Headers), o corpus de shaders, o
  `fingerprint.sh check` e o `msvc-check` (nenhum C++ tocado). Lacunas locais: nome do arquivo (`base-commit.txt`) e lugar do
  guarda (antes do `rm -rf "$base"`), decididos aqui.

### 12.13 Parecer do delta de R1-B3 sobre `49b4dc1` (revisor, 2026-11-14)

**Veredito:** aprovado. [B] abertos nesta peça: nenhum. R1-B3 fechado; R1-D1 incorporada por leitura.
Faixa da caixa 28: `4c1a82d..a4a468e`, pontos `fa788be` e `a4a468e`.

- **R1-B3 (verificado):** `build_identity_tests.sh`, `ir_build` e `be_build`, conferem o status de todas as chamadas dos
  construtores; `build_failed` acrescenta a falha ao acumulador que determina a saída 1. Carimbo vazio é recusado nas
  comparações de igualdade e de diferença; os outros casos exigem valores literais dos objetos ligados. O caso dirigido
  roda o roteiro real sob compilador que falha na flag marcada e exige status não zero, diagnóstico e ausência de sucesso.
  Não basta uma diferença entre carimbo válido e vazio para passar. As 14 verificações e a mutação de 12.12 são coerentes
  com o diff; não repetidas.
- **R1-D1 (verificado):** `native-mesh-harness/run.sh`, P6, resolve a base e descarta ambos os conjuntos de objetos quando
  o commit guardado falta ou difere, antes da extração e dos dois builds; mantém o reuso quando coincide. Resolve o caso
  da fonte extraída com data antiga sem modificar scripts históricos. O P6 inteiro continua sem execução nesta entrega;
  o teste do trecho isolado é evidência limitada, como 12.12 declara.
- **Limite do relato:** `build_failed` não interrompe imediatamente o roteiro: acumula a falha e ele continua até o
  retorno final. Isso satisfaz o requisito de recusar a suíte, mas a frase “para antes” de 12.12 não descreve o controle
  de fluxo. As guardas de carimbo não vazio continuam conferidas só por leitura.
- **Fora do diff:** nenhum achado crítico novo; Cache-B1 e Logs-B1/B2 preservam o encaminhamento anterior.

**Rodou:** só leitura do delta, dos chamadores e dos relatos; `git diff --check` limpo.
**Não rodou:** 14 casos/mutação já relatados, P6 completo, corpus, fingerprint, MSVC, GPU ou jogo: sem suspeita nova que
justifique repetir essas execuções. Este parecer fecha a ferramenta desta peça, sem substituir gates de produto.

### 12.14 Leitura do parecer 12.13 (planejador, 2026-11-14; sobre `fc573c7`)

R1 `aprovado`. Retificação do relato 12.12, que 12.13 aponta: `build_identity_tests.sh` **não para** no primeiro build
falho; acumula a falha em `build_failed` e segue até o fim, e a saída final é 1. O requisito de R1-B3 (a suíte não passa
com build falho) está cumprido assim; a frase "para antes" de 12.12 deve ser lida como "recusa a suíte". Sem mudança
de código.

## 13. Critérios de robustez e protótipo

### 13.1 As três evidências (revisão 3)

O núcleo só é chamado de robusto com:

1. **Os casos dirigidos passando sob escalonamentos diferentes das threads:** primeira escrita, vários
   canais, retomada dentro da entrada, reutilização pela CPU, remapeamento, escrita parcial de página, dois
   produtores na mesma faixa. "Escalonamentos diferentes": o harness injeta atrasos e trocas de ordem entre
   frente, trás e GPU falsa (como os harnesses TSan do split) e repete cada caso milhares de vezes.
2. **Nenhum consumidor usando bytes sem relação definida** entre produtor, versão e conclusão: todo
   consumidor de dados produzidos pela GPU passa pelo contrato de memória. Isso é conferido por inventário
   (lista dos consumidores e do caminho de cada um) e, no modo verificação, em tempo de execução.
3. **Falhas e dependências não resolvidas com comportamento explícito que preserva a consistência:** cada
   ponto de falha da seção 12.2 tem teste (exceção na validação, exceção no efeito, espera que estoura,
   produtor rejeitado).

### 13.2 Protótipo (próximo passo)

Pequeno, testável fora do jogo, e com a propriedade que a revisão pediu: **uma hipótese derrubada é
corrigida localmente, com evidência, sem contaminar o resto**.

- **Escopo:** o contrato de memória e o de sincronização, só para command lists.
  - `Dependência` com as condições que existem hoje (semáforo, syncpoint, WFI, bit de sync) e a regra de
    visibilidade como **um único ponto trocável** (`VisibilityRule`). A regra conservadora (`exact-drain`) é
    a referência e o padrão. A regra por dependências ("o produtor só é visível ao fetch depois de uma
    dependência satisfeita") é uma otimização experimental atrás do mesmo ponto, aplicável só onde uma
    condição verificável garanta a mesma versão dos bytes; nenhum consumidor muda ao trocar de regra. A
    evidência é o T1 (`tools/gpu-contract-harness/`): os casos `no_dependency` e
    `producer_after_wait_new_page` falham com a regra por dependências e passam com `exact-drain`.
  - `Transferência` com faixas, produtores incluídos, versão, fence e validade.
  - O consumidor "busca de command list" usando só essas duas interfaces.
- **Fora do escopo:** mudar o comportamento do emulador. O protótipo entra desligado, primeiro como o build
  de diagnóstico (`docs/gpu-produced-data-plan.md`, 4.1.2), que já usa as mesmas interfaces.
- **Pronto quando:** os casos da 13.1, item 1, passam no harness sob escalonamentos aleatórios; trocar a regra
  de visibilidade muda o resultado só dos casos que dependem dela; e a declaração da seção 2.2 (esperas,
  recursos retidos, custo sem uso, caminhos afetados) está escrita para ele.
- **Roda na nuvem:** harness e casos não precisam do PC do usuário. O jogo só entra depois, para a matriz
  do Bananza e o A/B do FE.
| (revisão do T1) Regra por dependências retirada da preferência de padrões; exact-drain como referência; custo não torna exato um caminho potencialmente incorreto | 12.3 (`list_fetch`, `macro_params`) e 13.2 |
