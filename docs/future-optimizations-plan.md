# Próxima etapa de desempenho da thread de trás: opções B, C0 e C (requisitos, desenho e escolha)

**Ordem do trabalho de desempenho:** `perf-ledger.md`, "Mapa de desempenho" (H1 e H2 são as opções daqui).

**Estado (2026-11-09): `parado`.** Nada daqui foi implementado e nenhum portão de 10.4 rodou. É a leitura do passo 7 de
`architecture-plan.md` 5.0 (pacote de draw na mesma thread), que começa depois dos jogos que param hoje.
No Ocarina a opção B espera C-1 e C-3 (nota de 2026-11-12 em 10.8: a cadeia frente/trás já é quase serial).

**De onde vem este doc.** Junta dois textos sobre as mesmas três opções, antes separados:
- os **requisitos de contrato** de cada opção (escrito em 2026-11-05 sobre `60a12ae`, a partir de uma recomendação do revisor):
  o texto corrido no começo das seções 2, 3 e 4, e as seções 0, 1 e 5 a 9;
- o **desenho da etapa 3** (escrito em 2026-11-04 no eden-fefw, release 1.12, revisado duas vezes; era
  `back-thread-phase3-design.md`): as subseções 2.1 a 2.5, 3.1, 4.1 a 4.4 e a seção 10. **Os números dele são de antes do
  Vibeden** (praça da cidade, rodadas 1 a 14 de `back-thread-split-plan.md` 3.7 a 3.22). Antes de retomar: refazer G1 a G4
  (10.4) com `EDEN_BACK_THREAD_STATS=1` na árvore atual, no ponto de medida do `AGENTS.md` 7, e conferir as seções 5 a 7 e a
  tabela de critérios de `implementation-plan-audit.md`.

Graus de certeza como nos outros planos: **verificado** (lido no código, com `arquivo:linha`), **medido** (número de um doc ou
commit, dizendo de quem), **hipótese**.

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

## 2. Opção B: separação entre engine e rasterizador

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

### 2.1 Forma

```
front (parsing, macros) ──ring 1──▶ engine (métodos, registradores, DrawManager) ──ring 2──▶ rasterizador (PrepareDraw, caches, scheduler, queries, fences) ──▶ worker Vulkan
```

- A thread **engine** executa `CallMethod`/`CallMultiMethod`, mantém `Maxwell3D::regs`, as flags de sujeira e o
  `DrawManager`, e transforma cada chamada de `RasterizerInterface` (`Draw`, `DrawIndirect`, `Clear`,
  `DispatchCompute`, `Query`, `SignalFence`, `SignalSyncPoint`, `FlushRegion`, `AccelerateDMA`, uploads inline,
  `BindChannel`, ...) num item do ring 2.
- A thread **rasterizador** é a única dona dos caches, do scheduler, do query cache e do fence manager (como a de
  trás é hoje). Ela precisa de uma **cópia própria dos registradores e do estado de draw** no ponto de cada item,
  porque o rasterizador lê `maxwell3d->regs`, `dirty.flags` e `draw_manager.draw_state` em todo lugar.

### 2.2 O que precisa viajar em ordem no ring 2

1. **Escritas de registrador.** Log de deltas (endereço, valor), como a frente já faz para a de trás (`FrontWrite`).
   O rasterizador aplica num `Maxwell3D` sombra e marca as mesmas flags. Custo: ~3,6 mi escritas/s repetidas do
   lado do rasterizador (estimado em 4-7% do tempo atual da thread de trás; **a medir**, portão G2).
2. **Escritas de memória do guest entre draws** (achado da revisão): `ProcessCBMultiData` → `WriteBlockCached`
   grava os bytes do constant buffer **na hora** (`maxwell_3d.cpp:702-715`, `memory_manager.cpp:492-495`), e o
   `Configure` do draw lê essa memória (handles de textura, `FlushCaching`). Com o rasterizador atrasado, o draw A
   leria os bytes do draw B. Opções:
   - **(a) adiar a escrita:** a engine não grava; manda (endereço, bytes) no ring 2 e o rasterizador grava e
     acumula. Problema: tudo que a engine lê dessa memória depois (macros que leem memória, `ReadMacroMemory`, que
     já drenam; DMA; leituras da CPU do jogo) passa a precisar esperar o rasterizador.
   - **(b) versionar:** a engine grava, e o item de draw leva uma cópia das janelas de constant buffer que o draw
     lê. Caro: os bancos de handles têm ~3.000 entradas; copiar por draw desfaz parte do ganho.
   - **(c) sincronizar antes de sobrescrever:** a engine espera o rasterizador passar do último draw que lê aquela
     região. Precisa saber quais regiões cada draw lê; é a (a) com outra contabilidade.
   A (a) é a única que não paga por draw. O mesmo vale para uploads inline (`AccelerateInlineToMemory`) e para o
   que mais escrever memória do lado da engine (DMA, `MaxwellDMA`, `KeplerMemory`).
3. **A fronteira do draw adiado:** `ProcessDirtyRegisters` emite o draw instanciado adiado antes de aplicar a
   escrita (`maxwell_3d.cpp:344-353`). O log precisa preservar essa ordem exata (o draw adiado vira um item antes
   da escrita que o disparou).
4. **Estado de canal:** `BindChannel`, `gpu_memory`, `kepler_compute`, troca de engine.

### 2.3 Sincronização

- Os **~780 acquires/s** do jogo hoje drenam a thread de trás (o release vem de QMD de compute, gravado por um
  callback que roda na hora no modo de fence padrão, `fence_manager.h:80-89`). Com B, o QMD é escalonado na engine
  e o callback roda no rasterizador (`SignalFenceCoalesced`): o acquire teria de drenar **os dois estágios**. Cada
  `Drain` passa a esvaziar um pipeline mais fundo. Alternativa a estudar: rodar o callback de soma na engine
  (é escrita de memória da CPU) e só a fence no rasterizador; precisa provar que nada do rasterizador depende da
  ordem dessa escrita.
- O `Finish` por frame da tabela de handles (`ConfigureImpl` → `DownloadMemory`) continua no rasterizador.
- Leituras da CPU do jogo (`FlushRegion`, `GetFlushArea`), fences, `SignalSyncPoint`, present: continuam no
  rasterizador, na ordem do ring; quem espera resultado (semáforos, DMA que lê memória escrita pela GPU) drena até
  o rasterizador.
- Lifetime: mesma conta da 5.2 de `back-thread-split-plan.md` (8 fatias, pool de 7 frames); o rasterizador continua sendo o produtor
  único do scheduler, então nada muda ali.

### 2.4 Ganho estimado

Vazão = 1 / max(estágio). Em unidades de tempo de parede, a thread de trás hoje está ~90 de 100 ocupada: engine
~13, compute/inline ~8, rasterizador ~65, outros ~4. Com B:
- engine: ~13 + a parte de engine de compute/inline + envio ao ring 2 (~2-3) ≈ **18-22**;
- rasterizador: ~65 + replicação de registradores (4-7, **a medir**, portão G2) + escritas de memória adiadas (~1-2)
  + a parte de cache de compute/inline (~5) ≈ **75-79**.

Ganho ideal sobre o trabalho ocupado: 90/79 ≈ **×1,14** a 90/75 ≈ **×1,20**, antes das bolhas dos ~780 `Drain`/s em
pipeline mais fundo (2-5%) e de mudanças de disputa de lock. Sobre ~44 ms de trabalho no pior ponto: **~37-39 ms**,
acima dos 33 ms. Os baldes incluem esperas, então isto é uma ordem de grandeza, não uma previsão.

O Maxwell3D sombra do rasterizador aplica os deltas sem executar métodos: em particular, não pode emitir de novo o
draw instanciado adiado que a engine já emitiu (o item do draw adiado vai no ring, na ordem; o sombra só copia o
estado).

### 2.5 Riscos e custo

- **Alto e global.** Toca a engine inteira, o rasterizador inteiro e todas as chamadas de `RasterizerInterface`.
  Erros de ordem aparecem como artefatos intermitentes (dados de um draw no outro), difíceis de reproduzir.
- Deadlocks novos com dois níveis de `Drain` e canais suspensos.
- O ganho depende de G2 (custo de replicar) e de G3 (profundidade de drenagem).
- Leituras da engine sobre memória que ela escreve: além das macros (que já drenam), o caminho de QMD lê
  descritores com `MemoryManager::ReadBlock`, que pode entrar no rasterizador para coerência; mudanças de canal e
  leituras da CPU do jogo também. Adiar escritas (2.2 a) exige ordenar todas essas leituras. O harness precisa de
  casos de leitura depois de escrita entre engines.
- Esforço: **semanas**. Interruptor obrigatório (`EDEN_GPU_SPLIT=3`, por exemplo). Harness com TSan do protocolo de
  dois rings e das escritas de memória adiadas antes do primeiro build do usuário.

## 3. Opção C0: descriptor sets persistentes por banco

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

### 3.1 Desenho: um set próprio por banco

Sem mudar a semântica dos shaders: o array do banco vai para um **descriptor set próprio** (set 1), montado uma vez
por banco e religado enquanto a geração do banco, os carimbos e a geração de views não mudam; o set por draw (set 0)
fica só com buffers e texturas comuns.

- Sai: `push images` do banco (cópia de ~6 KB por draw), comparação/`assign` do payload e o `UpdateDescriptorSet` de
  ~3.000 entradas no worker. Fica: `handles` (decodificação e `Build`), `resolve` (já com bancos reaproveitados) e o
  `Finish` da tabela.
- Ganho estimado: **~8-11%** (portão G1 também).
- **Allocator dedicado (pergunta 4 da revisão 1):** `ResourcePool::CommitResource` (`vk_resource_pool.cpp:17`)
  pega *qualquer* recurso livre e marca o tick; não existe "renovar o uso deste set", e chamar `Commit()` a cada uso
  não protege o set antigo. C0 precisa de um allocator de sets de banco com:
  - identidade do set (o banco que ele representa: hash dos TICs, carimbos dos bancos de views e samplers, geração
    de views, layout);
  - último uso = o `CurrentTick` do scheduler no momento em que o bind é gravado (cobre os usos ainda na fila do
    worker: aquele tick só é sinalizado depois da submissão e da conclusão na GPU);
  - aposentadoria quando o banco é invalidado (o set sai da tabela de identidade e só volta ao pool quando a GPU
    passa do último uso);
  - proibição de sobrescrever um set com consumidores pendentes (um banco novo sempre pega um set livre, nunca
    atualiza um em uso).
- O conteúdo do set é o mesmo `SampledImage` (view + sampler pela variante da imagem) que `PushImageDescriptors`
  escreve hoje, então as variantes de sampler ficam corretas por construção. A manutenção por draw do banco
  (aliases, LRU) continua.
- Outros riscos: recompilador e layout de pipeline com dois sets (moderado, sem mudar o que o shader lê).
- Esforço: **dias**. Não chega sozinho aos 30 FPS no pior ponto, mas é um passo do caminho C (o set do banco é o
  embrião do heap).

## 4. Opção C: heap bindless persistente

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

### 4.1 Forma

O problema que sobra é o próprio banco: ~7 mil draws/s ligam um array de ~2.950 entradas (lidas de um constant
buffer ou de um buffer escrito pela GPU), que a CPU decodifica (`handles`), resolve (`resolve`) e transforma em
descritores (`push images`) a cada draw, mesmo reaproveitando 99% dos bancos. No hardware, o shader lê o handle e
indexa a tabela TIC/TSC; a CPU não faz nada por draw.

C faz o mesmo **só para os arrays de banco** (os descritores com `buffer_source` e os arrays de constant buffer com
16+ elementos que hoje viram tabela compacta); texturas comuns continuam no caminho atual:

- **Heap persistente por tabela TIC:** um descriptor set (ou buffer) global com um array de imagens por tipo de view
  (2D, 2D array, cubo, 3D, ...) indexado pelo **índice TIC**, e samplers por **(TSC, variante)**. O sampler Vulkan
  não depende só do TSC: `Sampler::MakeKey` (`vk_texture_cache.cpp:2902`) escolhe a variante pela imagem do TIC
  (anisotropia suportada, nearest forçado em formato inteiro, redução min/max, border color, sRGB, swizzle; o
  `is_depth` nem entra). O heap precisa de um array de samplers por variante e de uma tabela de tradução por TIC
  que o shader consulte (índice TSC + variante da imagem), ou o caminho otimizado fica restrito aos pares
  comprovadamente equivalentes (portão C-1). Entradas inválidas, de tipo incompatível ou de formato inteiro onde o shader espera float apontam para a
  view nula do tipo (como `PushImageDescriptors` faz hoje).
- **Recompilador:** para esses descritores, em vez de `array[elemento]`, o shader lê o handle no constant buffer (já
  é um UBO ligado) ou no storage buffer, extrai TIC e TSC (com `via_header_index`, segundo handle, exclusões) e
  indexa o heap (`nonuniformEXT`). É o que o recompilador já faz para descobrir o índice do elemento, só que o
  resultado indexa o heap em vez do array do draw.
- **Cache de texturas:** mantém o heap em dia com a tabela TIC do canal. Dois problemas abertos:
  - **Versões do heap.** Atualizar um slot (update-after-bind ou não) não cria snapshot: se o draw A usa o TIC 10,
    a entrada muda e o draw B usa o mesmo slot, A pode ver a versão de B, tanto em comandos gravados ainda não
    submetidos quanto em trabalho na GPU. Trocar por view nula antes de destruir também não protege A. O protocolo
    precisa de versões imutáveis (slots novos por versão, com reaproveitamento só depois do tick da GPU) ou de
    sincronização de reuso, cobrindo mudanças dentro do mesmo frame (portão C-2).
  - **Preparação.** O reaproveitamento atual não é só "comparar uma geração": `TryReuseViewBank`
    (`texture_cache.h:2650-2690`) confere canal, endereço e limite da tabela e o snapshot da memória, e mesmo no
    acerto renova o LRU das imagens (uma vez por frame) e chama `PrepareImage` nas imagens com aliases **a cada
    draw**. Se a CPU deixar de ler os handles, ela precisa de um **conjunto conservador** dos TICs que o shader pode
    acessar para preparar uploads, layouts, aliases e feedback loops; preparar a tabela inteira pode custar mais que
    preparar o banco usado. Não há garantia, neste desenho, de eliminar todo o trabalho por draw.

### 4.2 O que sai da thread de trás

Por draw com banco: decodificar os ~2.950 handles e o `Build` da tabela compacta (parte de `handles`), resolver
views e samplers (`resolve`), montar e copiar descritores (`push images`, ~6 KB copiados e ~6,5 KB guardados por
draw), a comparação do payload e, no worker, o `UpdateDescriptorSet` de ~3.000 entradas. E **o `Finish` por frame
da tabela de handles**: o shader leria a tabela escrita pela GPU direto do buffer (bytes iguais em 100% dos
downloads medidos, rodada 11), sem a CPU precisar dela.

Fica: a manutenção do banco por draw que existe hoje mesmo no acerto (aliases, LRU, conferência da tabela), a do
heap (versões, variantes de sampler) e a preparação de um conjunto conservador de TICs.

### 4.3 Ganho estimado

Se os draws com banco forem a maior parte de `handles` (~10%), `push images` (~7,5%), `resolve` (~4%) e da
comparação/cópia de payload (~1,5%): **~18-23% da thread de trás**, mais o `Finish` por frame (~1-2%). **Portão G1:
medir essa fração** (os blocos hoje não separam draws com e sem banco). Resultado provável: **×1,2-1,3**, sem pipeline
mais fundo nem bolhas novas, **descontada** a manutenção que fica (acima). Ordem de grandeza: ~×1,15-1,25; no pior
ponto, ~35-38 ms, acima dos 33 ms sozinho. O lock dos caches também fica menos tempo seguro (menos disputa com as threads do
jogo).

Custo do lado da GPU: indexação não uniforme custa algo nos shaders desses draws; na NVIDIA costuma ser pequeno,
mas soma à GPU que já vai a ~85-100% a 30 FPS (ver 10.3). **Portão G4.**

### 4.4 Riscos e custo

- **Alto, mas local:** recompilador (só os descritores de banco), layout de pipeline (um set global a mais), cache de
  texturas (heap). Pode ficar atrás de interruptor por pipeline, com o caminho atual como fallback.
- **Recursos do dispositivo:** o fork desliga `runtimeDescriptorArray`, `UpdateAfterBind` e
  `UpdateUnusedWhilePending` (`vulkan_device.cpp:704-722`). Um heap atualizado entre draws precisa de
  update-after-bind (ou de trocar o set ligado quando muda, com versões por frame). Arrays de tamanho fixo (o
  limite da tabela TIC) evitam `runtimeDescriptorArray`. Conferir os limites da RTX
  (`maxPerStageDescriptorUpdateAfterBindSampledImages` etc.).
- **Portões de correção antes do protótipo:** C-1 (reproduzir todas as variantes de sampler) e C-2 (versões do heap
  entre draws).
- **Semântica:** escala de resolução por imagem (pode virar metadado por entrada do heap) (`rescaling.PushTexture`) não chega ao shader por entrada; com o
  usuário em 1x isso não pesa, mas precisa de regra (heap desligado com escala, ou flag por entrada num buffer).
  Formatos reinterpretados pela TIC, imagens com aliases e render targets amostrados (feedback loop) precisam do
  mesmo tratamento que `PrepareImageView`/`CheckFeedbackLoop` dão hoje, mas para o banco inteiro.
- **Validação:** comparação de imagens (captura) com e sem o heap, nos pontos fixos; validation layers.
- Esforço: **semanas**, concentrado no recompilador e no cache de texturas.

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

## 10. Escolha entre B, C0 e C: medição, portões e recomendação (do desenho da etapa 3, 2026-11-04)

Números do eden-fefw, pior ponto da praça, RTX 5060 Ti, 1x (ver o aviso do topo).

### 10.1 Onde estávamos e o que faltava

- **Pior ponto da praça (o escolhido para medir): 20-21 FPS** há várias rodadas. A thread de trás trabalha ali
  ~43-45 ms por frame (~3.700 draws a ~90% ocupada). Outros trechos melhoraram mais (um foi de 22 para 30, a vista
  aberta comparada com a 1.10 de 16 para 25), mas o pior ponto ainda não cruza o degrau seguinte.
- A tela emulada só aceita 33,3 ms (30 FPS) ou 50 ms (20 FPS) por frame; médias entre os dois saem como mistura.
- A thread de trás da GPU (`GpuSplit::BackLoop`) é o limite. Para 30 FPS estáveis no pior ponto, o trabalho dela
  por frame precisa cair **~25-27%** (de ~44 para menos de 33 ms). A GPU real, hoje ~67% a 20 FPS, iria a ~100% a 30
  FPS na resolução atual: ver 10.3.
- Distribuição medida (pior ponto, % do tempo de parede, ~90% ocupada; rodadas 12-14):

| Bloco | % | Origem |
| --- | --- | --- |
| Preparação de draws (`PrepareDraw`) | ~60 | handles ~10, push images ~7,5, stage buffers ~7, buffers ~6-8, flush caching ~8, resolve ~4, lock (esperar + soltar) ~7, resto ~10 |
| Trabalho próprio da engine (métodos, escritas de macro já sem as redundantes) | ~13 | 3,6 mi escritas de macro/s, ~48 por draw |
| Compute, upload inline | ~8 | engine |
| Início/fim de lista, fences, composite | ~2-3 | rasterizador |
| Ociosa | ~7-10 | pacing da tela e esperas pelo jogo |

As micro-otimizações renderam ~1-8% cada e estão perto do fim: o que sobra está espalhado em pedaços de 2-8%. Os
~25-27% que faltam só vêm de tirar um bloco inteiro da thread de trás. Dois caminhos: (B) mover o rasterizador para
outra thread, (C) parar de montar descritores de banco na CPU. Um terceiro, menor (C0), aparece no meio.

### 10.2 Comparação

| | B (segundo split) | C (heap bindless) | C0 (set por banco) |
| --- | --- | --- | --- |
| Ganho provável (ordem de grandeza) | ×1,14-1,20 antes de bolhas | ×1,15-1,25, descontada a manutenção | ×1,08-1,12 |
| Chega a 30 no pior ponto? | sozinho, não (~37-39 ms) | sozinho, não (~35-38 ms) | não |
| Onde mexe | engine + rasterizador inteiros | recompilador + cache de texturas (só bancos) | layout de pipeline + descritores de banco |
| Risco | alto, global (ordem, deadlock) | alto, local (shader, heap, recursos do dispositivo) | moderado |
| Esforço | semanas | semanas | dias |
| Fallback | `EDEN_GPU_SPLIT` | por pipeline | por pipeline |
| Efeito colateral bom | divide também a engine | remove o `Finish` por frame e reduz o lock | reduz o worker |
| Custo na GPU | nenhum | indexação não uniforme | nenhum |

### 10.3 Condições que valem para qualquer opção

- **GPU real:** o teste de resolução do usuário sustenta que o limite hoje é a CPU na configuração habitual. "67% ×
  1,5" é só um cenário, não uma previsão: medir a ocupação da GPU no pior ponto (portão G4) antes de contar com ela.
- Tudo atrás de interruptor, desligado até passar nos pontos fixos (praça, palácio, seleção de personagem, batalha).
- O usuário compila no Windows/MSVC com avisos como erro; cada rodada dele precisa trazer uma mudança candidata a
  padrão ou responder um portão.

### 10.4 Portões antes de escolher (um build de medição)

| Portão | Pergunta | Decide |
| --- | --- | --- |
| G1 | Que fração de `handles`, `resolve`, `push images` e da comparação de payload vem dos draws com banco? | Se ≥ 15%: C ou C0 valem; se < 10%: C perde a vantagem |
| G2 | Quanto custaria replicar as escritas de registrador do lado do rasterizador? (tempo de `ProcessDirtyRegisters` + tabelas de sujeira por escrita, hoje dentro de "macro writes") | Se > 8%: B perde a vantagem |
| G3 | Quantos itens o ring 2 teria entre um acquire e o release que ele espera (profundidade a drenar)? | Bolha de B |
| G4 | Ocupação da GPU real no pior ponto (perfil de GPU ou `EDEN_GPU_PROFILE`) | Se a GPU já passa de ~80%: qualquer opção precisa de resolução menor para os 30 |

### 10.5 Recomendação (a criticar)

Nenhuma das opções, sozinha, leva o pior ponto (20-21 FPS, ~44 ms de trabalho por frame) a 30 estáveis. Os ganhos
de B e C **não se multiplicam**: C tira trabalho justamente do rasterizador que B separaria. Depois de C, o tempo de B
é `max(engine, rasterizador) + comunicação e dependências`, recalculado com os estágios novos; a conta "44 / (1,25 ×
1,25)" da revisão 1 era só ilustrativa. Fora do pior ponto, qualquer uma já põe mais trechos em 30.


1. Rodar o build de medição do portão G1 (e G4).
2. Escrever o desenho do allocator de C0 (3.1) e revisá-lo; se G1 der o esperado (≥ 15%), implementar **C0**
   atrás de interruptor, medir.
3. **C** só depois dos portões de correção C-1 (variantes de sampler) e C-2 (versões do heap) resolvidos no papel.
4. **B** só depois de medir a partição exclusiva engine/rasterizador (G2, G3) e com o caso de leitura depois de
   escrita entre engines no harness.

### 10.6 Perguntas para o revisor

1. A estimativa de replicação de registradores em B (4-7%) é razoável, dado que cada escrita marca 2 tabelas de
   sujeira e pode emitir o draw adiado?
2. Para B, existe alguma leitura da engine sobre memória que ela mesma escreve entre draws (além das macros que já
   drenam) que tornaria a opção (a) de 2.2 inviável?
3. Para C, como tratar escala de resolução e feedback loops por entrada do heap sem voltar a ter trabalho por draw?
4. Para C0, o reaproveitamento do set entre frames é seguro com o `ResourcePool` atual se o set for "tocado" a cada
   uso, ou precisa de um pool próprio?
5. Há algum caminho menor que eu não listei que remova ≥ 15% sem ser B nem C?

### 10.7 Revisão 2 do desenho: o que mudou

| Apontamento (revisão adversarial) | Correção |
| --- | --- |
| C: dois arrays de samplers por TSC não reproduzem `Sampler::MakeKey` (variantes pela imagem) | Samplers por (TSC, variante) com tradução por TIC, ou caminho restrito; portão C-1 |
| C: update-after-bind não preserva a versão de cada draw | Versões imutáveis ou sincronização de reuso, cobrindo o mesmo frame; portão C-2 |
| C0: `CommitResource()` não renova um set específico | Allocator dedicado com identidade, último uso pelo tick de gravação, aposentadoria e sem sobrescrita em uso |
| C: preparar só quando a geração muda não basta (LRU e aliases por draw, conferência da tabela) | Manutenção por draw mantida na conta; conjunto conservador de TICs como problema aberto; ganho de C reduzido |
| B: ganho com tempo de parede e fração misturados | Normalizado: 90/79-90/75 ≈ ×1,14-1,20; ~37-39 ms no pior ponto |
| B + C multiplicados | Não se multiplicam; recalcular estágios depois de C |
| B: leituras além das macros (QMD `ReadBlock`, canal, CPU) | Listadas; harness com leitura depois de escrita entre engines |
| GPU "67% × 1,5" | Só cenário; portão G4 |

### 10.8 Nota de 2026-11-12: a opção B no Ocarina com a cadeia quase serial (planejador)

Os números de 10.1 a 10.5 são do FE no eden-fefw. No Ocarina, vista parada na saída da cabana (`perf-ledger.md` 2, partida
`084755`; medido, uma partida), o quadro de 35,4 ms é frente própria 8,8 + trás ocupada 27,3 + espera de fence 5,6 −
sobreposição 6,3: as duas threads do split já trabalham juntas só 6,3 ms por quadro, serializadas por ~1.000 drenos por
quadro (900 de `macro memory`, 108 de `semaphore acquire`) e pela espera de fence do acquire nativo. **Consequência
(dedução):** uma terceira thread separando engine e rasterizador (B) teria de esvaziar mais um estágio a cada um desses
drenos; no Ocarina, hoje, ela acrescenta bolhas antes de dividir trabalho. O que rende antes dela é tirar trabalho e tirar
pontos de serialização (`perf-ledger.md` 8.5: pares de draw vazios, escritas de macro em bloco, C-1 e C-3). **Quando
reavaliar B:** depois de C-1 e C-3, se a sobreposição medida entre frente e trás subir para perto do trabalho da frente e a
trás continuar acima de ~80% do quadro. O que derrubaria: um jogo de referência com poucos drenos por quadro e a trás no
limite (o FE não suspende canal, 0/s, mas não foi medido por esta conta).
