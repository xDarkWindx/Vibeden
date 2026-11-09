# Preparação para três otimizações futuras (sem obrigação na implementação atual)

Escrito em 2026-11-05 sobre `60a12ae`, a partir de uma recomendação do revisor. Graus de certeza como nos
outros planos: **verificado** (lido no código, com `arquivo:linha`), **medido** (número de um doc ou commit,
dizendo de quem), **hipótese**.

## 0. Propósito e limites

Três otimizações de desempenho do FE ficaram de fora até agora porque mudam demais a estrutura: separar a
engine do rasterizador, reaproveitar descriptor sets por banco e um heap bindless persistente. Este documento
**não** as coloca na implementação atual. Ele faz duas coisas:

1. Diz o que cada uma vai exigir dos contratos de `docs/architecture-plan.md` (seção 2.2), para que os contratos
   novos não fiquem específicos demais para command lists.
2. Dá a cada uma requisitos, um cenário de teste de aceitação e os custos a medir, para que ela possa entrar
   depois **localmente, atrás de chave, com testes e medição próprios, sem redefinir as garantias centrais de
   memória e sincronização** (critério de sucesso desta preparação).

Isso prepara o caminho; não pressupõe ganho nem promete implementação trivial.

**Regra:** nada de cópias, atômicos ou alocações por draw só por causa de uma possibilidade futura. A preparação
é de vocabulário e de interface, não de código no caminho quente.

## 1. Fatos compartilhados (e por que não são uma "versão" só)

As três otimizações e os contratos atuais precisam dos mesmos tipos de fato. Eles se relacionam, mas são fatos
diferentes, e misturá-los num único número de "versão" esconde exatamente os erros que o T1 achou.

| Fato | O que responde | Quem é o dono | Exemplo de erro se confundido |
| --- | --- | --- | --- |
| **Versão de bytes** | Que produtores estão incluídos nestes bytes | Caches (thread de trás) e as transferências | Usar bytes de antes do produtor (T1: `no_dependency`) |
| **Geração de descritor** | Que objeto Vulkan (view, sampler) um índice ou slot representa | Cache de texturas | Reaproveitar uma view apagada (f92cd68 deu geração própria ao reuso de descritores) |
| **Identidade de mapeamento** | A que memória física um endereço da GPU aponta | Memory manager | Transferência válida para o mapeamento antigo (T1: `remap`) |
| **Tempo de vida na GPU** | Até quando a GPU pode ler um recurso já enviado | Scheduler (ticks e fences) | Reciclar um set ou slot ainda em uso por um draw em voo |
| **Dependência satisfeita** | A condição que o jogo pediu vale | Sincronização (frente + quem satisfaz) | Começar antes de o produtor de outro canal existir (T1: `other_channel_missing_dependency`) |
| **Trabalho processado** | A thread de trás já gravou isso no fluxo | Ring do split | Tomar a posição no ring por conclusão |
| **Conclusão física** | A GPU terminou | Fence própria da operação | Tomar o syncpoint em Fast por conclusão (T1: `syncpoint_trusted_as_ready`) |
| **Publicação** | Outra thread pode ler o resultado | Quem produziu o resultado (release/acquire) | Ler a transferência antes da fence e da publicação |
| **Invalidação com motivo** | Por que algo deixou de valer | Quem detecta a mudança | Invalidar tudo por qualquer motivo (custo) ou nada (erro) |
| **Preservação e aposentadoria** | Uma versão antiga ainda tem consumidor em voo | Dono do recurso + tempo de vida | Sobrescrever o que um draw em voo ainda lê |

Os três últimos aparecem em todas as otimizações abaixo: é aí que a preparação comum rende.

## 2. Separação entre engine e rasterizador

**Contexto (verificado nos docs daqui):** é a opção B-split de `docs/back-thread-split-plan.md`, seção 9. A
thread de trás fica com os métodos da engine e o `DrawManager`, e uma thread nova com o `RasterizerVulkan`. Foi
adiada porque registradores não bastam: a engine grava memória do guest entre draws (`ProcessCBMultiData` →
`WriteBlockCached`), o rasterizador lê essa memória no draw, e as flags de sujeira são consumidas por vários
leitores (seção 3.14 e 9 daquele plano).

**O contrato precisa definir:**
- Que estado de registradores pertence a cada operação (o pacote de um draw).
- Que dados de memória são copiados, preservados ou consultados na posição certa do fluxo: constant buffers,
  argumentos indiretos, tabelas de handles. É o contrato de memória com "posição do consumidor" = a posição do
  draw, não a de uma entrada de lista.
- Quem administra caches, recursos e scheduler (hoje, a thread de trás; depois, a do rasterizador).
- Como representar dependências, resultados e conclusão sem um drain global por operação (semáforos, leituras
  de memória por macros, `AccelerateDMA` com retorno).

**Primeiro passo possível, na mesma thread:** a engine produz um pacote de draw e o rasterizador o consome
logo depois, sem thread nova. Isso testa a captura (registradores e versões de memória) sem introduzir
concorrência nova; o custo e a temporização ainda podem mudar (montar e ler o pacote custa) e são medidos. Um
modo de verificação compara o resultado com o caminho direto.

**Teste de aceitação:** enfileirar o draw A; modificar registradores e memória (constant buffer, argumento
indireto) para o draw B; atrasar o rasterizador; verificar que A usa os dados da sua posição e B os seus.

**Custos a medir no FE:** tamanho e custo de montar os pacotes, tráfego de memória das cópias, esperas novas
(cada consulta de volta ao rasterizador vira espera). Só depois de medidos dá para dizer se outro split
compensa (o plano do split estimou um teto de ×1,5, **não sustentado**, seção 3.14).

## 3. Descriptor sets persistentes por banco

**Contexto (verificado nos docs daqui):** o reuso de bancos já existe (`texture_cache/texture_bank_reuse.h`,
`docs/history/eden-fefw-handoff-aggressive.md`, "Estado"). O banco resolvido (views e samplers) é reaproveitado entre draws
quando a tabela, o snapshot e a `bank_generation` batem. Os descritores escritos são copiados em bloco
(`AddEntries`). Mas o `VkDescriptorSet` ainda é atualizado a cada draw. Na RTX do usuário o caminho é push ou
set, não descriptor buffer (**medido**, `docs/back-thread-split-plan.md` 3.14). Reaproveitar o próprio set
pularia a atualização e a alocação.

**O contrato precisa distinguir:**
- Identidade do banco, geração dos descritores e compatibilidade do layout exigido pelo pipeline.
- Mudança no conteúdo da imagem (os bytes; o set continua valendo) **versus** mudança no descritor ou no objeto
  Vulkan (o set deixa de valer).
- Validade lógica do set **versus** o tempo de vida dele enquanto a GPU executa.
- Reutilização do set **versus** preparação obrigatória das imagens e resolução de aliases (`PrepareImage`,
  `SynchronizeAliases`), que continua por draw.

**Alocação:** o allocator precisa preservar **aquele set específico** até o último uso terminar. Pegar outro
set livre do pool, ou só atualizar o tick de uma alocação nova, não garante isso.

**Teste de aceitação:** reutilizar o banco entre pipelines com layouts compatíveis; alterar o banco enquanto um
draw antigo continua em voo; verificar que o draw antigo conserva os descritores anteriores, e que pipelines com
layout incompatível não reutilizam o set.

**Custos a medir:** sets retidos (memória do pool), atualizações evitadas por segundo e frequência com que
draws seguidos com o mesmo banco usam layouts compatíveis. Esse último é a condição para valer a pena: sem um
contador dele, o protótipo não começa.

## 4. Heap bindless persistente

**Contexto:** é a opção C dos docs daqui (~10-20% estimados na thread de trás, semanas no recompilador;
`docs/back-thread-split-plan.md` 3.14, **estimativa**, não medida).

**O desenho precisa permitir:**
- Identidade estável dos recursos e gerações de descritor por slot.
- Preservar descritores antigos enquanto houver consumidores em voo; aposentar um slot só pela conclusão real
  na GPU do último uso, não pela posição no ring nem por um syncpoint.
- Trocar imagens e samplers sem alterar retroativamente draws em voo.
- Tratar destruição, recriação, mudança de resolução (rescaling) e aliases.
- Evoluir a representação dos índices usada pelos shaders (recompilador), sem fixar o formato agora.
- **Identidade do sampler inclui a interpretação efetiva:** o TSC bruto do guest não determina sozinho o
  descritor final (comparação de profundidade pedida pelo shader, filtro e anisotropia ajustados pelo emulador,
  reescala). A chave do slot é a do descritor final.

**Teste de aceitação:** substituir um recurso com consumidores antigos em voo; verificar que cada consumidor
acessa a sua versão e que nenhum slot é reciclado antes da hora.

**Custos a medir:** limites de descritores do dispositivo (desktop primeiro; Android fica no caminho atual),
memória do heap, atualizações por evento contra as por draw de hoje.

## 5. O que conferir nas interfaces atuais (passo 3 da sequência)

Para o experimento escolhido, após identificar as lacunas de coerência relevantes, conferir se as interfaces do
`tools/gpu-contract-harness/contracts.h` (e o que for para `src/video_core/` no T3) suportam os três cenários
sem acesso indevido aos caches nem dependências implícitas:

| Pergunta | Por que importa |
| --- | --- |
| `Transfer` aceita "posição do consumidor" de qualquer tipo (entrada de lista, draw, dispatch), ou supõe uma entrada de lista? | Separação engine/rasterizador |
| A validade (`valid_until`) é só de bytes e mapeamento, separada de geração de descritor? | Descriptor sets e heap (fatos diferentes, seção 1) |
| Existe um conceito de "último uso na GPU" (tick/fence) que um recurso retido possa consultar, separado da conclusão de uma transferência? | Sets persistentes e slots do heap |
| Uma `Dependency` pode ter como resultado um valor publicado (não só "satisfeita"), para consultas que hoje voltam do rasterizador na hora? | Separação engine/rasterizador |
| Invalidação carrega o motivo? | Medir por que reusos falham (como a linha "Texture banks" já faz) |

Se alguma resposta for "não", a mudança de interface é decidida nesse passo, explicitamente, e não dentro da
implementação de uma otimização.

## 6. Declaração obrigatória de cada extensão

Como no plano de arquitetura (seção 2.2): novas esperas, recursos retidos, custo quando não utilizada,
caminhos afetados e o teste correspondente. Cada uma atrás de chave própria, com A/B no FE.

Ao estudar outro fork, seguir `architecture-plan.md` 2.3: primeiro o comportamento exigido pelo consumidor e a
evidência de sua necessidade; depois a solução no código local, que pode ser totalmente diferente. Uma técnica
externa não vira requisito da interface. Para desempenho, identificar o trabalho/espera dispensável e provar a
preservação dos efeitos, sem exigir a mesma forma nem uma diferença artificial quando a solução semelhante for
a mais simples ou imposta pela plataforma.

## 7. Sequência recomendada (do revisor)

1. Acrescentar estes requisitos e cenários ao plano (este documento).
2. Conferir o estado de T3/T4 e resolver as lacunas relevantes ao experimento escolhido, com escopo explícito.
   Não exigir o fechamento de todos os problemas de coerência para qualquer otimização local: a auditoria
   `docs/implementation-plan-audit.md` lista os critérios por tipo de mudança e distingue código de produção do modelo.
3. Conferir se as interfaces suportam os três cenários (seção 5), **no consumidor real**. Hoje `Transfer`,
   `Dependency` e `valid_until` do harness não são APIs integradas dos caches; o modelo não satisfaz esse passo.
4. Escolher o primeiro protótipo pelos contadores. Os descriptor sets persistentes são um candidato,
   condicionados à reutilização entre layouts compatíveis (seção 3).
5. Avaliar a separação engine/rasterizador e o heap bindless em experimentos independentes.

## 8. Perguntas abertas

1. Quantos draws seguidos com o mesmo banco usam layouts compatíveis no FE? (Decide se a seção 3 vale.)
2. Quanto da thread de trás é hoje atualização de descriptor sets (no worker do Vulkan ou na própria thread)?
   O perfil da praça mostrou `PushImageDescriptors` em ~8,5% (**medido**, `docs/history/eden-fefw-handoff-aggressive.md`), que não
   é exatamente isso.
3. Para a separação engine/rasterizador: quais leituras do rasterizador de volta para a engine acontecem por
   draw, e quantas por segundo no FE? Cada uma vira espera.

## 9. Fontes externas a estudar (registrado em 2026-11-06)

**Fontes para serviços, SVCs e comportamento do Switch 2 que faltem aqui (usuário, 2026-11-08):**
[`Frizti/Fritchii`](https://github.com/Frizti/Fritchii) e
[`Eglantine-Community/Eglantine`](https://github.com/Eglantine-Community/Eglantine). Primeira consulta quando um jogo
pedir algo que não existe no Vibeden (por exemplo, um serviço que o `sm` não acha). Leitura apenas: cada achado vira
item próprio, com a semântica entendida, testado e portado como mudança nossa (AGENTS 4). Para consultar sem clonar
tudo: `git clone --depth 1 --filter=blob:none --sparse <url>` numa pasta de rascunho e `git sparse-checkout set <dir>`.
Primeira consulta registrada: o `auddmg:u` do Ocarina (`ocarina-plan.md` O1c), em Eglantine `78743f3` e Fritchii
`f66ea63`.

**Eglantine `nx2` até `ae9d3eb8d` (#755, 2026-11-07), triagem do planejador.** 710 commits sem merge desde
`01effa81a` (2026-11-01). A árvore do Vibeden veio inteira no commit raiz, então comparar assuntos não serve. O
método foi este: para cada commit que toca `src/`, medir que fração das linhas adicionadas já existe no mesmo arquivo
do Vibeden, e conferir à mão os candidatos por identificadores do diff. A nota baixa **não prova** ausência: o
`226162edf`, portado reescrito como `EDEN_FLUSH_DRAWS`, dá 0,11. O `a667551cd` (leitura de descritor numa página e
logs `TRACE`, 8% da trás no FE pelo autor) **já está** no Vibeden (`descriptor_table.h:44-48`). Ausentes, conferidos
pelos identificadores:

| Commit | O quê | Por que importa | Classe provável |
| --- | --- | --- | --- |
| `863730d82` | ids de view e sampler num vetor do `DescriptorTable` em vez de `unordered_map` (`texture_cache_base.h:94-95`) | por textura e sampler de cada draw; o FE é limitado pela trás | localizada, com teste da invalidação dos ids |
| `00285925f` | percorrer o `SlotVector` pulando palavras vazias do bitmap (`slot_vector.h`) | varreduras de caches e scheduler | localizada |
| `665938d0b` | parâmetros de macro nativa sem uma segunda cópia para a FIFO, com teste de JIT | macros por draw no Switch 2 | localizada |
| `202c6b035` | reaproveitar uniform buffers pequenos e iguais dentro do command buffer | uploads por draw; mexe no caminho do T4.3 | contrato |
| `56881674f` | compilar primeiro o pipeline que um draw está esperando | travadas de compilação | localizada |
| `226f92afd` | pausar, sem zerar, o contador de oclusão a cada submissão | é o item 7.5 (`gpu-contract-inventory.md`); o Frizti tem `e44ee5c7` | contrato |
| `fe2cd8be2` | não baixar dado da GPU sobre escrita mais nova da CPU | é o problema A (`f06e901a`, já listado) | contrato |
| `77bec7684` | ordenar escritas de compute antes de draws, leituras indiretas e esperas | sincronização; compute antes de geometria | contrato |
| `2cb4cc8bb` | liberar fences que carregam downloads só depois de os downloads chegarem (#72) | coerência dos downloads | contrato |
| `b6706b0c2` | `WaitIfEqual64` | `implementation-plan-audit.md` A1 | contrato |

**Ferramenta (lida em 2026-11-07, só o doc):** `docs/nx2/debug-mcp.md` do Eglantine, porte do Lichii #111 e da parte de
depuração do #184. Servidor opt-in só em loopback (`EDEN_NX2_DEBUG_SERVER`), JSON por linha, com adaptador MCP em
Python. Ferramentas: `status`, `screenshot`, `log_tail`/`log_filter`, `capture_frame` (alvos de cor de cada passe,
imagens de storage, opcionalmente texturas amostradas e buffers ligados; `manifest.jsonl` com draw, hashes, formatos e
estatísticas por canal), `reject_shaders`, `sample` (profiler por amostragem das threads `GPU` e `GPUBack`, só Windows),
`read_memory`/`search_memory`/`write_memory` (escrita só com `EDEN_NX2_DEBUG_WRITE=1`), `read_gpu_memory` e
injeção de entrada. O trabalho do renderer é pedido por um bloco com mutex e uma flag atômica, drenado no `TickFrame`
da thread dona, como pede o `architecture-plan.md` 4.1. Desligado, custa um `getenv` na carga e uma leitura atômica
relaxada por quadro e por programa. Interferências declaradas pelo autor: a captura lê de volta o quadro; a leitura da
memória do jogo pode rasgar e, em páginas da GPU, devolve a cópia da CPU. Nenhuma das peças existe no Vibeden.
Candidato a item próprio, por partes, antes de uma reescrita da thread de trás.

**Lição, não porte:** o `23457ccf7` conserta um crash no `Scheduler::SubmitExecution` em que outra thread usava o
scheduler enquanto a trás do split enviava. O defeito veio do flush adiado de fences e cópias de listas (#494,
`660e5f003`, `313463cd2`), que o Vibeden não tem. Isso reforça o item aberto do dono do `Composite` e do scheduler:
não portar o #494 sem resolver esse dono antes.

**Fora:**
- o `EDEN_NX2_FRAMES_AHEAD` do `747e30011` (+50% pelo autor) hoje só aparece comentado em `dist/nx2_switches.txt`,
  e nenhum código o lê;
- os substitutos por título (FSR 3.1 no lugar do DLSS do FE em `11cebf560`, `d125cfb41`; tensor do Bananza em
  `fef7d2fc6`; espera de quadro do Ocarina em `a23be213d`) ferem o `AGENTS.md` 4. O substituto do DLSS do FE só
  entraria como handler da L5, por identidade do programa, e com medida própria. O Vibeden não tem nenhum hoje;
- específicos de AMD, MoltenVK, Mesa e GPU em tiles.

**Atualização de pesquisa (2026-11-07):** comparação de mecanismos e hunks selecionados com o código real em
`docs/ocarina-lichii-adaptation-study.md`, sobre `eb6327a` e Lichii `91d1aada`. As listas históricas abaixo não são
status de implementação nem atribuição de ganho. O estudo identifica partes já presentes, fontes não integradas
(PRs #175/#176 estavam fechados sem merge), lacunas task/mesh/MME e requisitos para adaptação própria.

Só leitura; nada entra em bloco. Cada item é lido no código, portado como mudança própria e medido com A/B. Os
números são dos autores, em outro jogo e em outro hardware.

**Lichii do Frizti** (`https://github.com/Frizti/Lichii`, releases `frizti-v1` e `frizti-v2`, GPL-3.0; o alvo é o Ocarina
of Time numa RTX 4080; o build depende do split):
- **Contador de oclusão pausado, não zerado, a cada submissão** (zortos293#121, Kajcsi): é contrato de query, não
  otimização. Está em `docs/gpu-contract-inventory.md` 7.5.
- **As threads da GPU esperam menos uma pela outra e a de trás faz menos por draw:** de ~37-40 para ~44 fps em Kokiri,
  pelo relato, sem o mecanismo. Ler os commits do perf-9 (zortos293, nyakuoff): métodos 3D e upload de constant
  buffers mais baratos na trás, contabilidade de buffer mais barata, unswizzle de textura em paralelo.
- **Bindings de storage buffer em cache e upload direto dos bancos de uniform** (zortos293#175 e #176, mja00): encaixa
  na seção 3 (descriptor sets persistentes).
- **Stutter de shader:** pipelines do cache que a partida pula são construídos em threads de fundo; pipelines de mesh
  vão para o cache em disco.
- **Diagnósticos desligados por padrão:** `EDEN_NX2_FLASH_WATCH` (flashes de 1 a 2 frames, com o render pass),
  `EDEN_NX2_PENDING_WRITE_TRACE`, `EDEN_NX2_TABLE_POINTER_TRACE`.
- **Cuidados:** o próprio Frizti deixou de fora o zortos293#161 (geometria errada) e tem um bug aberto de superexposição.

**Lichii do zortos293, builds 88 a 95 (registrado em 2026-11-07).** O planejador leu só as mensagens e os tamanhos
dos commits; nada foi lido no código, portado ou medido. Origem: um post do r/SwitchPirates2 sobre o "build 95", em
que o Ocarina of Time numa RX 7800 XT foi de 12-25 para 50-60 fps. Quais commits explicam o ganho é **hipótese**: o
relato é de um usuário, numa AMD, e não separa os commits.
- **O que provavelmente explica o ganho na AMD** (pouco efeito esperado na RTX do usuário):
  - `68caa6c7` (#273, build 93): tipos de shader, novas tentativas de atomics e travadas do compilador na AMD (13
    arquivos);
  - `7223507e` (#329): o tamanho de subgrupo exigido era montado e não encadeado, então o driver escolhia o seu e
    quebrava o warp de 32 do convidado. A mensagem cita o Intel e a vegetação de mesh do OoT.
- **Ligados a contratos e itens abertos deste projeto** (ler primeiro; classe de contrato pelo `AGENTS.md` 2):
  - `f06e901a` (#397, do Eglantine-ducky): não baixar dado da GPU por cima de escrita mais nova da CPU, nas retiradas
    assíncronas e na aplicação das escritas seguradas. É o problema A do `t4-coherence-fix-plan.md` 2;
  - `6bb54dd8` (#425): o `UsageTracker` com shift de 64 para máscara vazia e o arredondamento de faixas parciais por
    bloco de 64 B. Comparar com o T4.1 deste projeto (`5aab322`), que já tratou UB e máscaras parciais;
  - Frizti `e44ee5c7` e `87203d59` (branch `oot-gather-fix`): o contador de oclusão pausado, não zerado, a cada
    submissão, e a query limitada entre submissões. É o item 7.5 do `gpu-contract-inventory.md`;
  - `7ae3e740` (#215): esperar os resultados pendentes de query antes das leituras de DMA de macro (flashes brancos
    do OoT);
  - `d1de145b` (#438): devolver os macros às engines quando o split para.
- **Desempenho na thread de trás e na frente** (o FE é limitado pela trás):
  - `079941fc` (#412): procurar o pipeline do draw uma vez só (~2,5% da trás no OoT, pelo autor) e pular subtrações
    e apagamentos que não tocam nada;
  - `2b70fc5e` (#413): responder `MustFlushRegion` sem a trava do buffer cache para páginas nunca escritas pela GPU
    (~8% da frente no OoT, pelo autor). Mexe em trava e coerência: classe de contrato;
  - `0a619eaa` (#414): não esperar a GPU para crescer o buffer de índices de quad;
  - `8f808165` (#418, experimental): fixar as threads do split em núcleos próprios.
- **Sem efeito na máquina do usuário:** `9fa4a71f` (#232), núcleos de desempenho em CPUs híbridas Intel; o Ryzen
  5700X não é híbrido.
- **Compatibilidade do OoT**, para quando ele entrar (`history/planner-2026-11.md` 4.1): `79f284ea` (#149, deadlock do split),
  `b8d81e20` (#410), além do `c9ebb5c3` do Frizti (o `WaitIfEqual64` e os rebaixamentos de shader).

**FEFW-Stable-with-60-FPS-Patch** (TheSneakyBadger, fork do release 1.12 deste projeto): a correção da pasta de save
(`profile_manager.cpp:575-586`, assunto à parte) e a correção da AMD para registros de shader lidos antes de escritos
(vinda do Eglantine).


### 9.1 Lichii × Fritchii (planejador, 2026-11-09; histórico git, só leitura)

Clones parciais (`--filter=blob:none`) de `zortos293/Lichii`, `Frizti/Lichii` e `Frizti/Fritchii`. Verificado no git:
- **`Frizti/Lichii` e `Frizti/Fritchii` são o mesmo repositório** (mesmo `nx2` em `f66ea633d`, mesmos branches).
- **O `nx2` do Fritchii é só um retrato do Lichii** (base `724aede4e`, 2026-11-04, mais um commit de README). O trabalho do Fritchii
  está no branch **`oot-gather-fix`**, de onde saem as versões (`fritchii-v5.3` = `1a7a3c03c`, 2026-11-09): 634 commits fora do Lichii
  (398 do Frizti; o resto são PRs do zortos e de outros, trazidos por 88 merges). O Lichii tem 195 commits fora dele.
- **Fritchii (`oot-gather-fix`)**: distribuição para jogar o Ocarina. Pré-compilação de shaders com receita gravada
  (`nx2_precompile`, "kept precompiled SPIR-V", chave nativa canônica, #896), bibliotecas de shader (GPL) por fabricante, fallback de
  task/mesh por compute para placas sem `VK_EXT_mesh_shader` (zortos #430/#569/#642/#841), atualizador, marca e **configurações impostas
  por título** (`frizti_settings` revisões 3–4: resolução, AA, precisão de CPU, caches), patches embutidos (Max Resolution,
  Occlusion Off, backoff do poll do OoT). Muito do `buffer_cache.h` (+893/−299 contra o Lichii atual).
- **Lichii (`nx2`)**: base de desenvolvimento, PRs numerados, mais genérico: semáforos e descriptor replay (#949, #979), geração de
  tradução por `DeviceMemoryManager` (#984), endurecimento de PFS0/RomFS/NCA/XCI (#947), traces de stutter e memória (#975, #951).
- **Tradutor nativo:** `lower_to_maxwell.h` do Fritchii `oot-gather-fix` e do Lichii `nx2` diferem em 12/7 linhas: no tradutor, os dois
  estão praticamente iguais hoje. Contra o `nx2` antigo do Fritchii (`f66ea63`) o tradutor cresceu ~3,7 mil linhas.

**Consequência para nós:** o S8.1 (`native-shader-gaps.md`, "Fritchii aceita 91 de 135") mediu o **retrato velho** (`f66ea63`), não o
Fritchii real; a conclusão "empatado com o Eglantine" vale para aquela data, não para hoje. Para comparar o tradutor, usar o Lichii
`nx2` atual (equivale ao Fritchii nesse arquivo). As escolhas por título do Fritchii (configurações impostas, patches por jogo) não
servem de modelo (AGENTS 4); os mecanismos genéricos (pré-compilação, fallback de mesh, pools) são leitura útil, item a item.

**Aproveitável de forma genérica (candidatos; cada um lido no código e desenhado como item próprio, nada portado em bloco):**

| Fonte | Mecanismo | Para quê aqui | Prioridade |
| --- | --- | --- | --- |
| Fritchii `nx2_precompile`, #896 | pré-compilação de pipelines por receita gravada, em segundo plano, com chave nativa canônica | travadas na primeira vez; importar/exportar cache por jogo, sem lista embutida no código | depois que o tradutor estabilizar (o sal do tradutor invalida o cache a cada mudança) |
| Lichii #949, #979 | aquisição de semáforo sem drenar, descriptor replay em draws de delta | custo da thread de trás (FE) | desempenho, após a cena 3D |
| Lichii #984 | gerações de tradução por `DeviceMemoryManager` | coerência com vários espaços de endereço | ler ao mexer no gerenciador de memória |
| Lichii #947 | endurecer leitores de PFS0/RomFS/NCA/XCI | arquivo malformado não derruba o processo | baixa, localizada |
| Lichii #975, #951 | traces de travada e de memória sob chave | diagnóstico (substitui parte do "relatório de saúde" que não existe) | média |
| Lichii #961 | aparar páginas do convidado todas zeradas | memória do host | baixa |
| Lichii #1016 | thread do HostTiming dorme no SO entre eventos | CPU ociosa | baixa, medir |
| zortos #430/#569/#642/#841 | task/mesh por compute sem `VK_EXT_mesh_shader` | portabilidade (GTX 10); a RTX do usuário tem a extensão | baixa |
| Fritchii, bibliotecas de shader (GPL) por fabricante | padrão por driver, não por jogo | compilação de pipelines | junto da pré-compilação |

Fora (AGENTS 4): configurações impostas por título (`frizti_settings`), patches embutidos por jogo (Max Resolution, Occlusion Off,
backoff do poll do OoT), atualizador e marca.
