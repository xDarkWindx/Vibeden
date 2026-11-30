# Ocarina andando: desenhos e pré-desenhos (P-1 a P-5, D1 a D3)

Desenhos dos passos do plano de `perf-ledger.md` 2, "Plano do quadro andando do Ocarina". A evidência está em
`gpu-contract-inventory.md` 7.10.28 a 7.10.31 e em `perf-ledger.md` 2 ("P-3 refinado"). Escrito pelo planejador em
2026-11-11, sobre `cf8f507`. Linhas de código citadas valem nesse commit.

**Ordem do trabalho de desempenho:** `plan.md` 1. **No registro `history/ocarina-walk-design-record.md` desde 2026-11-23:** os rascunhos e pedidos substituídos (1, 2, 8, 10, 16, 20, 26, 34), a rodada 37, os rascunhos de C-2 e P-2a (38, 39; a 41 fecha os dois) e o pré-desenho do C-3 (40). Este doc guarda os desenhos e o estado de cada item no quadro abaixo.

| Item | O quê | Estado | Quem age | Seção |
| --- | --- | --- | --- | --- |
| P-1 | relógio de GPU em nanossegundos para canal nativo, como política L4 | `aprovado`; padrão `nanoseconds` **confirmado pelo usuário em 2026-11-12**; rodada em `gpu-contract-inventory.md` 7.10.33 (a hipótese de estabilizar a sombra não se confirmou); falta a imagem do FE e o Pokopia | usuário | 9.1, 13, 15 |
| D1 | diagnóstico de imagens novas e tamanhos recriados | `aprovado`; Walk-B3 fechado no parecer 19; falta a rodada do Windows com o delta | usuário | 9.2, 13.2 |
| D3 | diagnóstico de escritas repetidas aplicadas | `aprovado`; diff em 15, custo ligado devido no Windows | usuário | 9.3, 13.3, 15 |
| D2 | diagnóstico que decide P-3 | `aprovado`; Walk-B5 fechado no parecer 28; linhas corrigidas a conferir no Windows | usuário | 12; pareceres no registro |
| Janela | janela do FrameStats como opção de Debug, padrão 4 s | `aprovado`; Walk-B6 fechado no parecer 29; UI/erro no arquivo a conferir no Windows | usuário | pareceres no registro |
| P-3 | as sombras e as travadas: S13d (a forma A) | `aprovado`; Windows feito (S13.46): a forma A traduz, **a sombra não aparece**; os suspeitos são B2b, B3 e B4 (`native-shader-gaps.md` S15), na rodada da noite de 2026-11-12 | usuário | `native-shader-gaps.md` S13.43, S13.46, S13.49 |
| P-3a | lembrar a recusa de tradução por programa | `parado`; D2 mostrou 48 combinações distintas em 54 recusas: a lembrança na sessão não ajuda; retoma só se sobrar recusa repetida depois do S13d | ninguém | 3 |
| P-2 | envio pulado da imagem nova; alvo substituído (memória) | P-2a `aprovado` (parecer 44; falta Windows); P-2b `aberto`; **destravado**: D1 mediu 57% a 78% dos bytes enviados com cópia que escreve a imagem inteira (`gpu-contract-inventory.md` 7.10.33); falta completar o desenho | planejador | 4 |
| P-4 | escritas de registrador repetidas no anel | `aberto`; **premissa revista em 2026-11-12**: a frente já descarta a repetição sem efeito e os métodos que repetem são gatilhos de draw; o que sobra é o par de draw vazio (nota no fim da seção 5; `perf-ledger.md` 2, "Parado na saída da cabana", itens 5 e 6) e, desde 2026-11-12, as escritas de macro em bloco (`perf-ledger.md` 8.5); um desenho só para os dois, depois da rodada do D4 e de C-R | planejador | 5 |
| C-2 | pulo das escritas sem efeito do laço de instância na frente | `aprovado`; parecer 44, falta Windows/custo | usuário | 38, 41.1, 42, 44 |
| D4 | destino de cada `draw.end` (desenhou, retorno cedo por motivo, instância acumulada, diferidos) | `aprovado`; falta Windows e medida de custo (Walk-D9) | usuário | 30, 31, 32 |
| D5 | o que a espera forçada de fence do acquire nativo entrega (quieta ou pendente, bytes e lotes de queries) | `aprovado`; Walk-B7/B8 fechados no delta; faltam linha e medida no Windows | usuário | 30, 31, 33 a 36 |
| P-5 | custo por draw e esperas das threads do jogo | `aberto`; ponteiros e os candidatos E1 a E7 de `perf-ledger.md` 8.4 (estruturas e chamadas por draw); espera perfil novo | planejador | 6 |

## 0. Como usar este doc

**Um desenho pronto tem, nesta ordem:** problema verificado (com grau: verificado, medido ou hipótese); mecanismo (o
quê, onde, dono, thread, lifetime, erro); o que não muda; o que fica diferente para o jogador; "aproveitar a obra"
(`AGENTS.md` 4); testes e mutações; medidas no Windows por jogo; o que derrubaria; perguntas ao revisor. O modelo de
fechamento é `handoff-template.md` 4.5.

**Para completar um pré-desenho (seções 3 a 6):**
1. Leia a seção inteira e os ponteiros dela. Não releia o resto do repositório.
2. Resolva cada item de "Falta conferir" **no código**, e escreva a resposta com arquivo e função. Sem isso, pare.
3. Se a seção diz "espera os números de Dn", só continue com a rodada do Windows que os traz. Sem o número, não desenhe:
   a regra de decisão de cada seção diz qual caminho o número escolhe.
4. Para referência de fork, leia o diff na **tag mais nova** (`AGENTS.md` 11). Os clones se fazem com
   `git clone --filter=blob:none <url>`; os SHAs estão na seção.
5. Escreva o desenho no formato acima, no lugar do pré-desenho, mude o estado no quadro e ponha o pedido em
   `docs/inbox/reviewer.md`. Não mande ao codador sem parecer.
6. O que cair fica escrito como **retirado**, com o motivo.

## 3. P-3a: lembrar a recusa de tradução por programa (pré-desenho)

**Problema (verificado, `perf-ledger.md` 2, "P-3 refinado"):** `PipelineCache::BuildNewGraphicsPipeline` →
`CreateGraphicsPipeline` → `Shader::Maxwell::TranslateProgram` roda na thread de trás (4,1% dela no perfil `181030`).
O pipeline recusado não é serializado (`CreateGraphicsPipeline()` sem argumentos: retorno antes de
`SerializeGraphicsPipeline`), e a recusa fica só em `graphics_cache` **por chave** (`graphics_key`, que inclui o estado
fixo). O mesmo conjunto de programas recusado é traduzido de novo a cada estado e a cada partida: 43 a 51 recusas por
partida, 5 dos 8 quadros acima de 70 ms andando. 40 de 51 são a forma A do S13d (`native-shader-gaps.md`).

**Ideia.** Guardar a recusa pelo conjunto de programas (`graphics_key.unique_hashes`), não pela chave inteira: (a) na
sessão, para a segunda chave com os mesmos programas não traduzir de novo; (b) em disco, sob o sal do tradutor
(`Shader::Ampere::NATIVE_TRANSLATOR_SALT`), para a partida seguinte não traduzir nenhuma vez. O draw continua
descartado como hoje; some a tradução. **Não substitui o S13d**, que é o que desenha as sombras.

**Falta conferir (no código, antes de desenhar):**
1. Onde a exceção nasce. Se for sempre dentro de `TranslateProgram` (que não recebe o estado fixo) a recusa independe
   do estado; se nascer no `EmitSPIRV` ou em `MakeRuntimeInfo`, depende, e a chave por programas não serve para essa
   classe. Ler `CreateGraphicsPipeline(pools, key, envs, ...)` até o `catch` que loga em `vk_pipeline_cache.cpp`.
2. Se a recusa depende de **memória do jogo lida na tradução** (a mensagem "table size 98368 bytes, stride 96" sugere
   que sim: `ir_opt/texture_pass.cpp`, `BufferTexture`). Se depende, a recusa pode deixar de valer quando o dado muda:
   dizer o que invalida a lembrança (hoje a lembrança por chave já ignora isso; registrar como risco declarado).
3. Como a recusa por endereço já existente funciona (`ShaderCache::NoteRejectionEvent`, `shader_cache.cpp`) e se dá
   para reaproveitar em vez de criar outra estrutura.
4. O formato do cache em disco (`SerializePipeline`, `LoadPipelines`, `shader_environment.cpp`): cabe um registro de
   recusa no mesmo arquivo, ou é arquivo ao lado? Versão e sal.

**Regra de decisão (com D2):** se as tentativas recusadas somarem menos de ~5 ms por minuto andando, o item não paga e
fica `parado` à espera do S13d. Se D2 mostrar que os quadros acima de 100 ms são essas tentativas, desenhar.

**Obrigações se virar desenho:** nada falha em silêncio (contador de draws descartados pela lembrança e uma linha de log
por conjunto recusado, uma vez); política ou chave para desligar; teste puro da estrutura com mutação; classe contrato
se mexer no formato do cache em disco.

## 4. P-2: envio pulado da imagem nova (pré-desenho; espera D1)

**Problema (medido, `gpu-contract-inventory.md` 7.10.30 e 7.10.31):** andando, 30 a 99 envios por segundo; os mais
caros são o alvo `D32_FLOAT` da sombra, 12 a 14,7 MiB, 8 a 14 ms cada, criado num clear que não o cobre (motivos
"canal ou aspecto" e "área, amostras ou clear que pode não rodar"; "profundidade maior que a área" dá zero). Os bytes
reenviados são iguais aos do envio anterior: o jogo não escreve ali. Depois de P-1 a contagem deve cair; o que sobrar é
deste item.

**Referências (ler o diff na tag antes de desenhar):**
- Eglantine `7795aac2a`: em `JoinImages`, se uma cópia de alias escreve a imagem inteira, não envia nem faz as cópias
  anteriores (lido pelo planejador; as condições estão em D1, seção 2).
- Fritchii, tag `fritchii-v5.8.4`, `texture_cache.h`, `JoinImages`: `overwritten_by_clear` (recusa com "join copies
  pending", cisalhamento, alvo menor ligado, canais) e `overwritten_by_copies` (comentário sobre o `D32` do Ocarina);
  `f93124a6b` (profundidade maior que a cor). zortos `aa26fafa7`, `f9bb2e49c`.
- O nosso passo 1 e 2 de 7.10: `gpu-contract-inventory.md` 7.10.11 e 7.10.18 (o predicado do clear e
  `receives_contents`), `texture_cache/clear_cover.h`, `tools/clear-cover-harness`.

**Acrescentado pela rodada P-0 (7.10.32):**
- o motivo dominante dos alvos enviados é "área, amostras ou clear que pode não rodar" (6 a 84/s); entre os envios
  caros aparecem tamanhos com a largura arredondada para 16 (1600x1597, 1504x1498, 1408x1402): o clear cobre o tamanho
  real e a imagem tem pixels de largura a mais. É o primeiro caso a conferir em D1;
- **segunda metade do item, P-2b, alvo substituído:** ao andar, a memória de textura cresce ~200 MiB por segundo até o
  teto (7,8 → 11,0 GiB em 16 s), porque cada tamanho da sombra deixa a imagem para trás e o descarte de contidas não
  alcança alvos que o clear não cobre. Referência: Fritchii `8921f9ba7` e `f549632af` (alvo substituído por outro de
  forma diferente sobre a mesma memória morre depois de N quadros sem uso, sem download; nunca para forma lida pela
  CPU), `SweepColdImages`. Aqui o equivalente é estender a política `contained_images` ou criar regra irmã: decidir
  no desenho. Requisito de 7.10.4 (placa de 8 GB) torna esta metade obrigatória.

**Regra de decisão (com D1):**
- se a maior parte dos bytes enviados tem cópia que escreve a imagem inteira: portar a regra das cópias (porte próprio,
  usando o predicado puro de D1);
- se a maior parte é alvo de profundidade recusado por "área" sem cópia que cubra: descobrir qual condição do clear
  falha (cisalhamento menor que a imagem? o Fritchii registra um caso de largura arredondada para 16) e desenhar a
  regra para ela, como mitigação declarada se relaxar conteúdo fora da área (`AGENTS.md` 4.1);
- se for "canal ou aspecto": ver qual clear cria o alvo (cor com profundidade ligada?) antes de qualquer regra.

**Falta conferir:** em `JoinImages`, a ordem entre o envio e as cópias (as cópias rodam depois do envio, da mais antiga
para a mais nova?); o que `receives_contents` cobre hoje; se pular o envio muda o rastreio (`TrackImage`) e as marcas
`CpuModified` da imagem nova (o Eglantine limpa `CpuModified` e rastreia; o Fritchii também).

**Obrigações:** classe contrato (`JoinImages`, cache de texturas); contador de envios pulados por regra e bytes; teste
puro com mutações; A/B no Ocarina e no FE; a exatidão: o conteúdo que a cópia não escreve tem de continuar vindo da
memória do jogo.

## 5. P-4: escritas de registrador repetidas no anel (pré-desenho; espera D3)

**Problema (medido, sem repartição):** `other busy` de 5,2 ms por quadro parado e 8,1 ms andando; 75 a 107 mil escritas
de macro por quadro passam pelo anel; no perfil, o laço da thread de trás (`GpuSplit::BackLoopImpl`) tem 14,8% do tempo
dela no próprio corpo.

**Referências:** `perf-ledger.md` 6, item 9 (Fritchii `9b8b6fdd`: escrita de registrador com o mesmo valor descartada
cedo na frente; macro da frente 250 → 236 ms/s). O log do Fritchii v5.7 imprime `GPU split batched writes per second:
split_batch.macro_sunk ..., split_batch.pairs ... in split_batch.pair_blocks ...` (`video_core/gpu_split.cpp`,
`ReportBatched`): eles afundam escritas na frente e mandam pares em blocos. Achar os commits com
`git log -S split_batch` na tag `fritchii-v5.8.4` e ler os diffs.

**Onde mexeria aqui:** `Maxwell3D::FrontWrite` (`engines/maxwell_3d.cpp`), que já mantém a sombra dos registradores na
frente (`fs.shadow`, `shadow_kept`), e `GpuSplit::MacroWrite` (`gpu_split.h`).

**Falta conferir:** quais métodos têm efeito ao serem escritos mesmo com o mesmo valor (draw, clear, report, upload de
macro, chamadas de firmware, bind de constant buffer e todo o `switch` de `Maxwell3D::ProcessMethodCall`): só registrador
sem efeito de escrita pode ser descartado. **Comandos continuam exatos** (`AGENTS.md` 4): descartar uma escrita só vale
quando é provado que ela não muda estado nem dispara nada. O que a regra da frente do split permite consultar
(`AGENTS.md` 4: a frente não consulta caches nem o scheduler).

**Regra de decisão (com D3):** se menos de ~20% das escritas repetem o valor, o item não paga: `parado`. Se a maior
parte se concentra em poucos métodos sem efeito de escrita, desenhar o descarte só para eles. Blocos de pares são um
segundo desenho, depois.

**Obrigações:** classe contrato (ordem e exatidão de comandos); teste que compare o estado final dos registradores com e
sem o descarte numa sequência gravada; contador de escritas descartadas; A/B no FE e no Ocarina.

**Premissa revista (planejador, 2026-11-12; partida `084755`, build `23e3908`; análise em `perf-ledger.md` 2, "Parado na
saída da cabana", itens 5 e 6).** Os dois itens de "Falta conferir" e a regra de decisão acima ficam respondidos assim:
- **Retirado: "descartar na frente a escrita que repete o valor".** Já existe: `Maxwell3D::FrontWrite` retorna antes do
  anel quando o método não está na `execution_mask`, o registrador e a sombra já têm o valor e não há laço de instância
  pendente (verificado; vem do commit do split). O D3 conta o que a trás aplica, depois desse filtro.
- **Os três métodos de 7.10.33 são gatilhos:** `0x585` é `draw.end`, `0x586` é `draw.begin`, `0x35e` é
  `vertex_buffer.count` (verificado em `engines/maxwell_3d.h`); os dez mais repetidos são todos gatilhos (draw, dados e
  bind de constant buffer, report, clear de report) e somam 91% das repetições. A regra "acima de 20% repete" não mede
  o que pode ser descartado.
- **O que sobra para o P-4:** de cada sete pares `draw.begin`/`draw.end` só um vira draw (medido); os outros retornam
  cedo em `DrawManager::ProcessDraw` (objeto cortado) **ou** são instâncias de um laço que vira um draw diferido; a
  segunda leitura (`perf-ledger.md` 2, R2) tem indícios das duas. Primeiro o diagnóstico **D4** (localizada, sob
  `BackStats::Enabled()`): `draw.end` por modo (geral desenhado, geral com retorno cedo por motivo: `count` zero,
  `instance_count` zero, condição falsa, execução falhada; instância acumulada), instâncias por draw diferido e pares
  por draw. Depois o desenho: laço de instância acumulado na frente, par vazio resolvido na frente ou pares em bloco
  (`split_batch` da referência). Continua contrato: comandos exatos (`AGENTS.md` 4).

**Escritas de macro em bloco (planejador, 2026-11-12, pedido do usuário; contexto em `perf-ledger.md` 8.5).** Segundo
corte do volume do anel, para o mesmo desenho dos pares (aproveitar a obra, `AGENTS.md` 4: os dois mexem em
`Maxwell3D::FrontWrite`, `GpuSplit::MacroWrite` e `GpuSplit::Execute`).
- **Como é hoje (verificado em `4899646`):** a escrita **comum** a um registrador fora da `execution_mask` (a máscara vem de
  `Maxwell3D::IsMethodExecutable`) vai para o `method_sink` da engine na trás e é aplicada em lote por `ConsumeSinkImpl`
  (sombra e `ProcessDirtyRegisters`, em ordem) antes do próximo método executável. A escrita **de macro**, executável ou
  não, vai como entrada `Direct` (`GpuSplit::MacroWrite`); a trás chama `ConsumeSinkTimed` e depois `CallMethod` virtual
  (`ProcessShadowRam`, `ProcessDirtyRegisters` e o `switch` de `ProcessMethodCall`) para cada uma. A frente já descarta a
  escrita de macro sem efeito que repete o valor (`FrontWrite`); o resto chega uma a uma.
- **Proposta:** a frente junta as escritas de macro seguidas a registradores fora da `execution_mask` numa entrada só
  (método e argumento por escrita, como o `Multi` faz para um método); a trás aplica a sombra e o
  `ProcessDirtyRegisters` de cada uma, em ordem, sem a chamada virtual nem o `switch`. Gatilhos e métodos executáveis
  continuam uma entrada cada, na mesma posição.
- **O que o desenho tem de provar:** (a) que `ProcessMethodCall` não faz nada para método fora da `execution_mask` (é a
  mesma premissa do `method_sink`, que o caminho comum já usa; conferir o `default` do `switch`); (b) a ordem com o draw
  diferido: `ProcessDirtyRegisters` emite o `DrawDeferred` antes da escrita de método fora do laço de instância, e o bloco
  tem de fazer o mesmo, escrita a escrita; (c) a sombra: o bloco leva o argumento cru, como hoje, porque o modo
  `Replay` lê a sombra da trás; (d) as falhas nativas: a escrita `Direct` hoje não limpa as flags (`ClearNativeFailures`),
  e o bloco não pode passar a limpar; (e) que nada na trás lê registrador entre duas escritas do mesmo bloco.
- **Referência:** o Fritchii conta `split_batch.macro_sunk` (`video_core/gpu_split.cpp`, `ReportBatched`, tag
  `fritchii-v5.8.4`); ler o diff (`git log -S split_batch`) antes do desenho (`AGENTS.md` 4 e 11).
- **Tamanho (hipótese):** parte dos 10,6 ms do `other busy`; ~1,5 a 3 ms por quadro depois do corte dos pares (que já
  leva parte dessas escritas), mais `Reserve`/`Commit` na frente. A medida que decide é a contagem de escritas de macro
  fora da `execution_mask` por quadro, que o D3 não separa: um contador de uma linha sob `BackStats::Enabled()` no
  mesmo build do desenho.
- **Classe:** contrato (ordem e exatidão de comandos, `AGENTS.md` 4); teste que compare o estado final dos registradores e
  das flags de dirty com e sem o bloco numa sequência gravada; A/B no FE e no Ocarina.

## 6. P-5: custo por draw e esperas das threads do jogo (ponteiros)

Só depois de P-1 a P-4, com perfil de CPU novo. Medido hoje, andando: 7,5 ms por quadro em draws (1.444 draws, ~5,2 µs
cada, sem `resolve` nem pipeline) e 8,6 ms por quadro de threads do jogo esperando em `OnCPUWrite`. Candidatos, todos de
`perf-ledger.md` 6 e 6.1: zortos `c7e807d` (pular a sincronização de aliases quando nenhum mudou) e `079941f` (pipeline
procurado uma vez por draw); item 8 (`a34e72fe` e seguintes: escritas do jogo em páginas nunca escritas pela GPU sem os
mutexes); item 3 (`c338269b`: `FlushCommands` não submete vazio). A frente espera a trás 26 ms por quadro andando e a
trás fica ociosa ~6,5 ms. ~~A serialização entre as duas não tem medida própria.~~ **Medida desde 2026-11-12** na vista
parada (`perf-ledger.md` 2, "Parado na saída da cabana", item 2 e R6): as duas threads só se sobrepõem 6,3 ms por quadro.

**Candidatos de estrutura e de chamadas por draw (planejador, 2026-11-12; `perf-ledger.md` 8.4, perfil `084755`):** E1
`DeviceContiguousSize` (mutex, varredura linear e passeio por página a cada binding de storage nativo; contrato 7.9); E2
`FlushCaching` por draw (coerência; primeiro um contador); E3 `IsRegionGpuModified` (árvore, filtro por bitmap); E4 chave do
pipeline recalculada em todo draw sem dirty; E5 `FindBuffer` (configuração lida a cada chamada; storage e texture buffers
resolvidos em todo draw); E6 teste de VPRS por pipeline; E7 LRU e aliases (já o zortos `c7e807d` acima). Juntos, ~4% a 8%
da trás como teto (hipótese). E5 (a configuração) e E6 são mecânicos e podem ir num lote; E1, E3 e E4 são localizados, cada
um com teste; E2 é contrato.

## 7. Fora dos itens

- **Velocidade do jogo:** a lógica do Ocarina anda um passo por quadro (usuário, 2026-11-11: no Fritchii também, e no
  console o normal é a velocidade de 60 FPS). A meta deste jogo, para a velocidade certa, é 60 FPS.
  **Adendo (usuário, 2026-11-11):** o Fritchii vem com um add-on "dynamic fps", instalado e ligado por padrão, que
  acerta a velocidade com o FPS variando (o usuário o tinha desligado nas comparações). É um mod do jogo, não emulação.
  Item `aberto`, baixa prioridade até a imagem e o quadro: ver como o fork o distribui (pasta de add-ons do título) e se
  cabe aqui como dado por título que o jogador liga (`AGENTS.md` 4, perfil por título como dado, nunca código por jogo).
- **Opções do Fritchii nas capturas do usuário (2026-11-11):** `GPU Mode: Fast`, `VRAM Usage Mode: Conservative`,
  `ASTC: GPU` com `BC3`, `Sync Memory Operations` e `Force maximum clocks` **desligados**, `GPU Clocks: Boost`, memória
  de 8 GB. As nossas partidas tinham `sync_memory_operations` e `force_max_clock` **ligados** e memória de 12 GB. Aqui
  `sync_memory_operations` só liga o sinal de sincronização no fim de uma lista de comandos
  (`dma_pusher.cpp`); nas partidas ele aparece como 390 drenos por segundo (13 ms/s). Para comparar com o Fritchii, as
  partidas devem usar as mesmas opções.

## 9. P-1, D1 e D3: desenho fechado (planejador, 2026-11-11; sobre `547e13f`)

Substitui as seções 1 e 2 para o codador, menos D2, que ficou bloqueado (Walk-B1 e Walk-B2) e segue na seção 10. O
parecer é a seção 8. Três entregas no mesmo lote, **um commit por item, nesta ordem**: P-1, D1, D3.

### 9.1 P-1, relógio de GPU em nanossegundos para canal nativo (classe contrato)

- **Problema (verificado):** `GPU::Impl::GetTicks` (`video_core/gpu.cpp`) devolve `CoreTiming::GetGPUTicks()` dividido
  por 1, 256 ou 512 para todo título. Título nativo do Switch 2 lê o timestamp de report como nanossegundos (zortos
  `2940d9fab`, `01ee235c1`; grau: afirmação da referência). Medido aqui: trocar `GPU Clocks` de `Boost` para `Normal`
  leva o Ocarina andando de 25,7 a 31,9 FPS e as criações de imagem de 6,9 a 1,9 por quadro
  (`gpu-contract-inventory.md` 7.10.32).
- **Mecanismo:**
  1. Cabeçalho puro novo `src/video_core/gpu_timestamp.h` (namespace `Tegra`), citando repositório e SHAs da origem:
     `NativeClockDivisor(Settings::GpuClock)` (1, 4, 16 para `Normal`, `Boost`, `Overclock`) e o gabarito
     `ReadGpuTimestamp(const Timing&, bool native_ns, Settings::GpuClock, u64 present_ns)`. Com `native_ns`:
     `now = timing.GetGlobalTimeNs()`; se `now <= present_ns` devolve `now`; senão
     `present_ns + (now - present_ns) / NativeClockDivisor(clock)`. Sem `native_ns`: `timing.GetGPUTicks()` dividido
     por 1, 256 ou 512, como hoje.
  2. `GPU::Impl`: `std::atomic<u64> present_ns{0}`, gravado em `RendererFrameEndNotify` com
     `CoreTiming::GetGlobalTimeNs()`; `std::atomic<bool> native_channel_seen{false}`, ligado em `InitChannel` quando o
     canal tem `Control::ChannelState::native_abi`; `GetTicks()` chama
     `ReadGpuTimestamp(system.CoreTiming(), native_channel_seen && política, gpu_clock, present_ns)`.
  3. Política L4 em `core/policy_registry.h`: entrada `native_gpu_time`, limite `Process`, sem apelido de variável,
     modos `nanoseconds` (padrão) e `legacy-ticks` (o comportamento de hoje para todos). `Snapshot` ganha o campo;
     `docs/env-switches.md` e `tools/policy-harness` no mesmo commit.
  4. **Regra de sessão (Walk-D2):** depois do primeiro canal nativo, **todo** report daquela GPU recebe nanossegundos,
     inclusive o de um canal não nativo que exista na mesma sessão. Na primeira vez em que a sessão tiver canais das
     duas ABIs, um `LOG_WARNING` (uma vez) diz isso.
  5. Log: uma linha `LOG_INFO`, uma vez por partida, no primeiro canal nativo: modo efetivo da política, valor de
     `GPU Clocks` e divisor. A descrição da opção `GPU Clocks` (`qt_common/config/shared_translation.cpp`) ganha uma
     frase: em título do Switch 2 a opção encurta só o tempo desde o último quadro apresentado.
- **Dono, thread e lifetime:** dois atômicos no `GPU::Impl`, leitura e escrita relaxadas; `GetTicks` na thread que
  publica o report, `RendererFrameEndNotify` na thread que compõe; sem lock, espera ou alocação. O `GPU::Impl` é
  recriado por partida, e as marcas com ele.
- **Não muda:** a assinatura de `GetTicks` e os seus chamadores (`QueryCacheBase::CounterReport`,
  `Maxwell3D::StampQueryResult`, rasterizadores OpenGL e nulo); o momento em que o timestamp é tirado; canal de título
  do Switch 1 numa sessão sem canal nativo; o padrão `Boost`.
- **Testes (nuvem; a forma do harness é do codador, ampliando um existente se couber):**
  - legado em 1, 256 e 512; nativo em `Normal` (devolve `now`), `Boost` e `Overclock`;
  - `now <= present_ns` devolve `now`; os limites do truncamento (`now = 1`, `present_ns = 0`, divisor 4 devolve 0);
  - propriedades, com modo e divisor fixos (Walk-D1): se `present_ns <= now`, então
    `0 <= now - resultado <= now - present_ns`; sequência com `now` e `present_ns` crescentes não decresce;
  - `native_ns` falso com a política em `nanoseconds` fica no legado; a regra de sessão do item 4 (marca ligada vale
    para qualquer chamada seguinte);
  - política: padrão, os dois modos e modo inválido, no `policy-harness`.
  - **Mutações, cada uma derrubando caso por asserção:** divisores trocados; sem a guarda `now <= present_ns`; dividir
    `now` inteiro em vez do intervalo desde o present; caminho legado para nativo; política ignorada.
- **Medidas e validação (Windows, um build, mesmo dia, braços alternados):** perfis `base` (padrão novo) e `legacy`
  (`EDEN_POLICY=native_gpu_time=legacy-ticks`), com `EDEN_BACK_THREAD_STATS=1`. Ocarina `Bc3`, 15 s parado e 2 a 3 min
  andando: `base` com `GPU Clocks` em `Boost` e em `Normal`, e `legacy` com `Boost` (três partidas): criações e envios
  por quadro e tamanhos distintos (D1), quedas por minuto, `1% low`, média, e a resolução que o jogo escolhe. FE na
  praça, Bananza na caverna e Pokopia: abre, imagem igual, quadros nos dois braços.
- **Deixas do revisor:** Walk-D1: incorporada (a desigualdade não estrita e os limites nos testes; a fórmula não
  muda); grau verificado no parecer. Walk-D2: incorporada como regra de sessão declarada, testada e com aviso no log;
  decisão por canal do report **descartada** agora: a referência usa marca global, `UsesNativeAbi` depende do processo
  da sessão, e capturar a origem do report na publicação adiada é mecanismo novo sem ocorrência que o peça (grau:
  leitura do parecer, item 1). O que a retomaria: o aviso das duas ABIs aparecer num log.
- **Pare se:** `native_abi` não estiver posto quando `InitChannel` roda em algum caminho de inicialização; o
  `policy-harness` exigir mudança de formato do registro; `GetGlobalTimeNs` não puder ser chamado da thread que
  publica o report.

### 9.2 D1, por que a imagem nova foi enviada (classe localizada; só estatística)

- **Problema:** os contadores de hoje não dizem, por formato, por que o alvo de profundidade da sombra é enviado, nem
  se uma cópia de alias o cobriria (`gpu-contract-inventory.md` 7.10.31, 7.10.32).
- **Mecanismo:** sob `BackStats::Enabled()`, em `TextureCache<P>::JoinImages` (`texture_cache/texture_cache.h`, o
  bloco depois de "TODO: Only upload what we need") e em `IsCreatedByCoveringClear`, só para imagem nova com 1 MiB ou
  mais de bytes do jogo; linha nova no relatório de `back_thread_stats.cpp`, em contagem e KiB por intervalo:
  1. enviadas e não enviadas, por caminho (alvo criado em clear, textura amostrada, outro);
  2. nos alvos de clear não cobertos, o motivo (`ClearCover::Verdict`) separado por tipo de formato (cor,
     profundidade, profundidade com estêncil);
  3. das enviadas: quantas tinham cópia em `join_copies_to_do` e quantas tinham **uma cópia que escreve a imagem
     inteira**. O predicado vai num cabeçalho puro novo (por exemplo `texture_cache/alias_cover.h`), pela definição do
     Eglantine `7795aac2a` (`alias_copy` e `writes_whole_image`): cópia de alias; origem 2D, mesmo formato, mesmas
     amostras, modificada pela GPU, não modificada pela CPU, `IsSafeGpuCopy`, sem `UnwrittenSparse`; para cada nível
     da imagem nova, uma cópia com destino na origem, camada base 0, todas as camadas e extensão em blocos maior ou
     igual à do nível;
  4. os tamanhos distintos criados no intervalo no endereço mais recriado: quantos, o menor e o maior lado, e quantos
     têm largura diferente da altura.
- **Dono, thread e lifetime:** contadores atômicos de `BackStats::shared`, como os da métrica 9; nada novo.
- **Não muda:** nenhuma decisão de envio. **O predicado só conta** (parecer, "D1/D3 e a decisão seguinte").
- **Testes:** o predicado puro com casos (cobre; nível descoberto; formato diferente; origem modificada pela CPU; cópia
  menor que o nível; várias camadas) e mutações que derrubem cada condição; ampliar o `clear-cover-harness` se couber.
- **Medidas e validação:** a rodada de 9.1 lê a linha nova. Interferência a declarar no relato: um laço sobre as
  cópias já calculadas, só para imagem de 1 MiB ou mais; nenhuma leitura de memória do jogo.
- **Pare se:** contar exigir consultar o cache fora do lock que `JoinImages` já tem.

### 9.3 D3, escritas que repetem o valor do registrador (classe localizada; só estatística)

- **Problema:** `other busy` é a maior parcela sem repartição (7,7 ms por quadro andando, 7.10.32).
- **Mecanismo:** sob `BackStats::Enabled()`, contar no ponto em que a escrita é **efetivamente aplicada** ao
  registrador (Walk-D3: `Maxwell3D::ProcessDirtyRegisters` ou o equivalente depois de `ProcessShadowRam`, e não na
  entrada do anel nem antes de `ConsumeSinkImpl`), sem contar duas vezes: escritas aplicadas por origem (macro,
  direta), quantas repetem o valor que o registrador já tem, e os dez métodos mais repetidos (número e contagem).
  Linha nova no relatório, com os denominadores.
- **Dono, thread e lifetime:** contadores atômicos de `BackStats::shared` e uma tabela por método zerada a cada
  relatório, escrita só pela thread que aplica.
- **Não muda:** nenhuma escrita é descartada. Repetir o valor não prova que o método não tem efeito: essa filtragem é
  obrigação de P-4 (seção 5).
- **Testes:** caso puro da tabela de contagem se ela for separável; senão, conferência por leitura e o relato diz.
- **Medidas e validação:** a rodada de 9.1 lê a linha; o relato diz o custo com as estatísticas ligadas, e o FE mede.
- **Deixas do revisor:** Walk-D3: incorporada (ponto de observação e sem dupla contagem), grau verificado no parecer.
- **Pare se:** o ponto de aplicação não distinguir a origem macro da direta sem estado novo entre threads.

## 12. D2: desenho fechado (planejador, 2026-11-11; sobre `551c761`)

Substitui a seção 10 para o codador. Pareceres: seções 8 e 11.

- **Problema (verificado):** os quadros longos ao andar coincidem com construção de pipeline na thread de trás
  (`perf-ledger.md` 2, "P-3 refinado"), mas não há medida do tempo dessas tentativas nem do que há nos quadros longos
  sem linha no log.
- **Mecanismo:**
  1. **O que se mede:** trabalho de CPU de quem constrói pipelines e envia imagens, **no intervalo entre dois presents
     consecutivos**. Não é trabalho de um quadro emulado. Um evento conta inteiro no intervalo em que **termina**; no
     empate com o present, vale a ordem do mutex (Walk-D4).
  2. **Dono:** os acumuladores do intervalo aberto, a cópia do pior intervalo e os totais do período ficam dentro do hub
     de quadros (`video_core/frame_stats.h`, `Hub`), sob o mutex dele, por sessão.
  3. **Três operações, todas sob esse mutex e sem nada além de somas e cópias dentro dele** (C5 do hub: copiar sob o
     mutex, formatar e logar fora; nenhuma espera de GPU, consulta a cache ou tradução na região crítica):
     - `NoteWork(tipo, duração)`, chamada ao **fim** de cada evento pela thread que o fez: construção de pipeline com o
       desfecho (construído, recusado, enfileirado) e envio de imagem. Soma no intervalo aberto e nos totais;
     - o fechamento do quadro, onde `Hub::Push` já fecha: compara o intervalo com o pior do período, guarda cópia
       imutável do pior e zera o aberto;
     - a leitura do relatório: devolve um instantâneo (o pior pacote, os totais, o início, o fim e a duração do
       período, e os quadros fechados nele) e zera o pior e os totais.
  4. **Relatório, por período:** (a) totais por desfecho, com contagem e milissegundos; envios, com contagem e
     milissegundos; início, fim e duração do período; quadros fechados; (b) o pior intervalo fechado do período, com a
     duração e os acumuladores só dele; (c) quantos intervalos passaram de 40, 50 e 100 ms. O texto do relatório diz
     que os totais podem incluir eventos do intervalo ainda aberto e o pior só olha intervalos fechados (Walk-D4).
  5. **Fim de sessão (Walk-D5):** `Hub::End` devolve também os totais ainda não lidos e marca o intervalo aberto como
     parcial, sem contá-lo como present completo. `NoteWork` depois de `End` é rejeitada como as outras chamadas
     tardias. Sessão nova começa zerada; o hub fechado não é reaberto.
  6. **Fim da partida, uma linha:** recusas de `CreateGraphicsPipeline` por classe de mensagem e quantas combinações
     distintas de programas (`graphics_key.unique_hashes`) estão atrás delas.
- **Dono, thread e lifetime:** estado do hub, da sessão; quem chama `NoteWork` é a thread do evento; quem fecha é quem
  chama o present; quem lê é o relatório. Nenhum estado novo fora do hub.
- **Não muda:** o que o FrameStats mede e grava hoje; nenhum caminho com as estatísticas desligadas além do teste de
  `BackStats::Enabled()` que guarda cada `NoteWork`.
- **Como se usa o resultado (regra de P-3a):** `60 × milissegundos_recusados / segundos_observados`, somando só os
  períodos **inteiros** dentro do trecho jogado (Walk-D4: não ratear período cortado pela carga).
- **Testes (`tools/frame-stats-harness`, relógio falso, o build com TSan que ele já tem):** conservação (a soma dos
  totais dos períodos, mais o que `End` devolve, é a soma do que entrou); tentativa recusada fora do pior intervalo
  aparece nos totais; evento que atravessa o present cai no intervalo em que termina; `NoteWork` concorrente com o
  fechamento e com a leitura; ler duas vezes não duplica; fim sem present seguinte; `NoteWork` depois de `End`; sessão
  nova zerada. **Mutações:** não zerar o aberto no fechamento; somar no pior em vez do aberto; zerar os totais no
  fechamento em vez de na leitura; `End` sem devolver os totais.
- **Medidas e validação:** a rodada de 9.1 lê as linhas. O relato diz a interferência (um lock por evento com as
  estatísticas ligadas) e o FE mede o custo.
- **Deixas do revisor:** Walk-D4: incorporada (itens 1, 4 e a regra de uso). Walk-D5: incorporada (item 5 e os testes).
- **Pare se:** `Hub::Push` não for o único ponto que fecha o quadro; algum evento a instrumentar terminar em thread que
  não pode tomar o mutex do hub (por exemplo, dentro de outra região crítica do hub).

## 13. Relato: P-1, D1 e D3 (codador, 2026-11-11; `e79eb54..efd0c3a`)

Implementado pelo desenho fechado 9.1 a 9.3, um commit por item, nesta ordem: P-1 `356f8d6`, D1 `503ce37`, D3
`efd0c3a`. Nenhuma condição de "Pare se" disparou. Linhas citadas valem em `efd0c3a`.

### 13.1 P-1 (`356f8d6`)

- `video_core/gpu_timestamp.h` (novo; porte próprio de `zortos293/lichii` `2940d9fab` e `01ee235c1`, a fórmula igual à
  da tag): `NativeClockDivisor` (1, 4, 16), `LegacyClockDivisor` (1, 256, 512, o que estava em `gpu.cpp`) e
  `ReadGpuTimestamp`. A regra de sessão ficou numa classe pura do mesmo cabeçalho, `GpuTimestampSession`
  (`NoteChannel`, `Nanoseconds`, `NotePresent`, `PresentNs`), com os atômicos que 9.1 põe no `GPU::Impl`: o
  `GPU::Impl` tem um membro dela (`gpu.cpp`, junto de `current_sync_fence`), criado com a política. **Lacuna local:** a
  forma (classe no cabeçalho em vez de três atômicos soltos), para que a regra de sessão e a política tenham teste puro;
  dono, thread e lifetime são os de 9.1.
- `GPU::Impl::InitChannel` anota o canal: no primeiro nativo, uma `LOG_INFO` com o modo, `GPU Clocks` e o divisor; na
  primeira vez com as duas ABIs, uma `LOG_WARNING`. `RendererFrameEndNotify` grava o present. `GetTicks` chama
  `ReadGpuTimestamp` com `Nanoseconds()` e o present.
- Política `native_gpu_time` (`core/policy_registry.h`, quarta entrada, sem apelido): `nanoseconds` (padrão,
  classificado `experimental` com a nota "A/B against legacy-ticks owed before main", como o parecer 8 pede) e
  `legacy-ticks` (`compat`). `Snapshot::native_gpu_nanoseconds`. `docs/env-switches.md` e a descrição de `GPU Clocks`
  atualizados.
- **Condições de parada conferidas.** `native_abi` é posto em `nvhost_gpu::OnOpen` (`nvhost_gpu.cpp:142`), e os três
  `InitChannel` vêm de ioctls do mesmo descritor (`nvhost_gpu.cpp:228`, `:261`, `:374`), depois do open (verificado por
  leitura). O `policy-harness` aceitou a entrada sem mudar o formato do registro. `GetGlobalTimeNs` tem o mesmo padrão
  de acesso que o `GetGPUTicks` já chamado dessa thread (`core_timing.cpp:240` e `:317`; no modo de um núcleo, os dois
  leem `cpu_ticks` sem sincronia, como antes).
- **Testes.** `src/tests/video_core/gpu_timestamp.cpp` (também no `tests.exe`), rodado por `tools/gpu-timestamp-harness`
  (novo): 6 casos / 240.037 asserções, no `-O2` e com ASan+UBSan, ordem declarada e aleatória (sementes 11 e 12). Cobre o
  legado nos três divisores, o nativo nos três, `now <= present`, os limites do truncamento (`now = 1`, present 0,
  divisor 4 devolve 0), as propriedades de Walk-D1 sobre 20.000 leituras por divisor (`0 <= now - resultado <=
  now - present` e não decrescente com `now` e present crescentes), e a regra de sessão com a política nos dois modos.
  `mutants.py`: **7 de 7 derrubadas por asserção, controle 0 de 6**: divisores nativos trocados, divisores legados
  trocados, sem a guarda `now <= present`, dividir `now` inteiro, caminho legado para nativo, política ignorada, regra
  por canal em vez de por sessão. `policy-harness`: 44 casos puros / 370 asserções nos dois builds e sementes, mais os
  processos isolados; mutações: 44 de 44, com 4 novas (padrão `legacy-ticks`, projeção invertida, projeção lendo a
  entrada vizinha, classificação `compat`).

### 13.2 D1 (`503ce37`)

- `texture_cache/alias_cover.h` (novo): `IsCopied` (as condições do laço de cópias da junção), `WritesWholeImage` (pela
  definição de `Eglantine-Community/Eglantine` `7795aac2a`) e `RecreatedSizes` (os tamanhos criados no endereço mais
  recriado do intervalo, no máximo 64 tamanhos distintos por endereço).
- **Lacuna local:** o cache não tem a flag `UnwrittenSparse` do Eglantine. O predicado exclui imagens `Sparse` (memória
  não contínua), que as contêm: a contagem só pode sair menor, nunca maior. Também se exige que **as duas** imagens
  sejam 2D (9.2 diz "origem 2D"; a referência confere a imagem nova): exigir as duas só pode contar menos.
- **Onde conta.** `TextureCache<P>::NoteJoinForStats` (`texture_cache.h`), chamada em `JoinImages` sob
  `BackStats::Enabled()` e só para imagem nova de 1 MiB ou mais, **depois** do laço de `AddImageAlias` e antes do laço
  de cópias. Motivo: as cópias de alias (`aliased_images[...].copies`) só existem depois de `AddImageAlias`, que roda
  depois de `RefreshContents`; contar onde o envio é decidido não acharia as cópias. É a mesma chamada de `JoinImages`,
  sob o mesmo lock: a condição de parada (consultar o cache fora do lock) não dispara. O motivo do clear vem de
  `IsCreatedByCoveringClear`, que agora guarda o índice que já calculava (`join_clear_reason_stats`).
- **Linha nova** no relatório (`back_thread_stats.cpp`, depois de `Upload path`): `New images from a join, 1 MiB or
  more (D1)`: enviadas e não enviadas por caminho (alvo em clear, textura amostrada, outro), em contagem e KiB por
  segundo; alvos de clear não cobertos por motivo (canal ou aspecto, camadas ou níveis, área, recebe conteúdo) e por tipo
  (cor, profundidade, profundidade com estêncil ou só estêncil); das enviadas, com cópia de junção e com cópia de alias
  que escreve a imagem inteira; endereço mais recriado com criações, tamanhos distintos, menor e maior lado e quantos
  não são quadrados. **Interferência:** um laço sobre as cópias já calculadas, só para imagem de 1 MiB ou mais, com as
  estatísticas ligadas; nenhuma leitura de memória do jogo; uma inserção num mapa por imagem dessas.
- **Testes.** `src/tests/video_core/alias_cover.cpp` (também no `tests.exe`), no `clear-cover-harness` (62 casos ao
  todo; 9 do D1). Mutações do D1: **28 de 28 derrubadas por asserção** (cada condição do predicado e da tabela);
  bateria inteira do harness: 43 + 61 + 28. Duas sobreviventes iniciais foram tratadas: uma condição redundante na
  tabela (`address == top.address`, sempre implicada pela contagem) saiu do código; um lado mínimo vindo da altura não
  era exercitado e ganhou caso.

### 13.3 D3 (`efd0c3a`)

- **Onde conta:** em `Maxwell3D::ProcessDirtyRegisters`, sob `BackStats::Enabled()`, antes de gravar o registro: o valor
  depois da sombra, uma vez por escrita aplicada (Walk-D3). Origem por um `thread_local` (`BackStats::applying_macro_write`,
  posto por `MacroWriteScope`) que a própria thread que aplica liga: em `CallMacroMethod` em volta de `Execute` (sem o
  split ou com ele em 1) e em `GpuSplit` em volta do `CallMethod` das entradas `Direct` (`gpu_split.cpp`), que só
  `MacroWrite` produz (`gpu_split.h`). As do sink e as de `CallMethod` fora disso contam como diretas.
- **Condição de parada conferida (verificado por leitura):** a origem não precisa de estado novo entre threads; o bit
  `Direct` já atravessa o anel. A tabela por método (`video_core/register_write_stats.h`, novo) é escrita pela thread que
  aplica e lida e zerada pelo relatório, que roda na mesma thread de desenho (`PrepareDraw` chama `MaybeReport`). A
  frente do split só aplica escritas em `Maxwell3D::Front`, depois de `split.Drain`, com a trás parada.
- **Para ler a linha:** com o split em 2 (padrão), `Maxwell3D::FrontWrite` já descarta na frente as escritas de método
  não executável que mantêm o valor e a sombra. A trás vê menos repetições do que o anel recebe; a linha mede o que é
  aplicado, como 9.3 pede, e não o que o jogo manda.
- **Linha nova:** `Register writes applied to the 3D engine (D3)`: diretas e de macro por segundo, as que repetem o
  valor em cada uma, e os dez métodos mais repetidos. **Interferência:** com as estatísticas ligadas, uma comparação e
  dois contadores por escrita aplicada, e um contador por método repetido; o custo é medido na rodada (o FE mede).
- **Testes.** `src/tests/video_core/register_write_stats.cpp` (também no `tests.exe`), por `tools/register-write-harness`
  (novo): 3 casos / 32 asserções, `-O2` e ASan+UBSan, sementes 11 e 12. Mutações: **8 de 8 derrubadas por asserção**.
  Fora, **não derrubada pelo teste atual** (corrigido pela deixa Walk-D7, seção 16; antes dito "equivalente", o que
  estava errado): trocar `method >= Methods` por `>` faz o índice `Methods` sair do `std::array`, comportamento
  indefinido que aqui cai no membro seguinte, `outside`, com a mesma contagem; nenhuma asserção separa os dois. Ver 17.
- A contagem em `ProcessDirtyRegisters` e a origem não têm harness: leitura na revisão e a rodada.

### 13.4 O que rodou e o que não

- `msvc-check` por item: P-1 sobre `e0f8b6f`, 6 arquivos, 5 verificados (o `shared_translation.cpp` precisa do Qt);
  D1 e D3, 6 arquivos cada, todos verificados; **0 achados** nos três.
- Objetos com g++ 13: `gpu.cpp`, `vk_texture_cache_base.cpp` e `gl_texture_cache_base.cpp` (as duas instanciações do
  cache), `back_thread_stats.cpp`, `engines/maxwell_3d.cpp` e `gpu_split.cpp`: compilam; nenhum aviso novo (os dois de
  `maxwell_3d.cpp` são preexistentes, os mesmos sem a mudança). Sintaxe do `log_stub.cpp` do `native-shader-harness`,
  que inclui `back_thread_stats.h`.
- **Não rodou:** link do emulador e MSVC; o `shared_translation.cpp` (Qt); as fiações no `GPU::Impl`, no `JoinImages` e
  no `ProcessDirtyRegisters` não têm harness. Os harnesses que só incluem `back_thread_stats.h` (`storage-cache`,
  `command-list`) não rodaram: a mudança ali é campo novo e uma tabela inline.

### 13.5 Para a rodada (9.1 a 9.3)

O build da rodada de 9.1: as três partidas do Ocarina `Bc3` (`base` em `Boost` e em `Normal`, `legacy` em `Boost`),
com `EDEN_BACK_THREAD_STATS=1`. A partida de `legacy` confirma que o modo é selecionável pela linha `[Policy]
effective` (`native_gpu_time=legacy-ticks`) e pela linha `GPU timestamp:` do primeiro canal nativo. As linhas D1 e D3
saem de toda partida com estatísticas. FE, Bananza e Pokopia: abrir, imagem e quadros (9.1); no FE, nenhuma linha
`GPU timestamp:` (sem canal nativo).

## 30. Decisão sobre a ordem da vista parada (C-R a C-4) e pedido dos diagnósticos D4 e D5 (planejador, 2026-11-12; sobre `6f14665`)

Lido `perf-ledger.md` 2, "Parado na saída da cabana" (três leituras, de outra sessão do planejador). Conferido por
leitura só o trecho central: `engines/puller.cpp`, `ProcessSemaphoreTriggerMethod`: o acquire não satisfeito depois do
dreno chama `rasterizer->ReleaseFences(true)` sob `acquire_fence_ticks`, e `acquire_ready_after_fences` conta quando a
espera muda a resposta. O resto fica com o grau que o ledger dá.

**Decisão: a ordem proposta vale, com dois acréscimos.**
1. **C-R decide o rumo e vem antes de qualquer desenho de desempenho** (rodada do usuário, sem código): se a referência
   desenha menos nesta vista, o trabalho é achar a resposta da emulação que muda o que o jogo manda (oclusão, tempo de
   GPU, culling), e C-1 a C-4 rendem pouco; se desenha o mesmo, C-1 a C-4 são o caminho. C-00 e C-0 vão na mesma rodada.
2. **As sombras continuam à frente** (ordem da seção 1 de `AGENTS.md`: imagem antes de velocidade): B3 e B2b têm o
   codador assim que os pareceres voltarem.
3. **Enquanto o codador está parado e a rodada não vem, entram os dois diagnósticos que qualquer um dos rumos pede**
   (abaixo). São baratos, não mudam comportamento e respondem R2 e a pergunta em aberto de C-1.

**Pedido ao codador: D4 e D5 (classe localizada: diagnóstico sob `BackStats::Enabled()`, desligado por padrão).**

- **D4, o destino de cada `draw.end`** (`engines/draw_manager.cpp`, `DrawManager::ProcessDraw` e o caminho diferido).
  Contar, por segundo, na linha de relatório da thread de trás: `draw.end` em modo geral que **desenhou**; em modo geral
  com **retorno cedo**, por motivo (`count` zero; `instance_count` zero; condição de renderização falsa; execução
  falhada; outro); `draw.end` que **acumulou instância**; draws diferidos emitidos e a soma das instâncias deles (dá
  instâncias por draw diferido). **Custo:** esse caminho passa ~390 mil vezes por segundo no Ocarina e é a thread que
  limita (`perf-ledger.md` 2, R1): contadores **locais da thread de trás, sem atômico**, lidos no relatório pelo
  mecanismo que os outros contadores locais dela já usam; nenhum `rdtsc` novo. Se não houver mecanismo local, pare e
  reporte em vez de usar `shared`.
- **D5, o que a espera forçada de fence entrega** (`engines/puller.cpp`, o `ReleaseFences(true)` do acquire nativo;
  ~190 vezes por segundo). Contar por segundo: esperas com o gerenciador de fences **quieto** no momento da chamada
  (sem download, query, operação nem fence pendente: a condição que o Fritchii `fritchii-v5.8.4` usa para pular a
  espera, `engines/puller.cpp`/`fence_manager.h`, EXP3 no código de lá); esperas com algo pendente, e nessas os
  **bytes de download** que a espera entregou à memória do jogo e o número de queries publicadas. Função pura para a
  classificação "quieto", com teste.
- **Testes:** as classificações como funções puras (motivo do retorno cedo; quieto ou não), com caso por valor e
  mutação por asserção; a fiação é do Windows. `docs/env-switches.md` não muda (sem chave nova).
- **Não fazer:** mudar o que `ProcessDraw` ou o acquire fazem; pular espera nenhuma; mexer no D3.
- **Windows:** Ocarina parado na saída da cabana ~30 s, perfil `base`: as duas linhas novas. D4 diz se os pares são
  instâncias ou retorno cedo (decide o desenho de C-2); D5 diz quanto de C-1 é seguro (esperas com o gerenciador quieto).
- **Resposta:** modelo 4.2, seção nova 31.

## 31. Relato: D4 e D5, destino de cada `draw.end` e o que a espera forçada de fence entrega (codador, 2026-11-12; `fbc8be5..9e34611`)

Dois commits, um por diagnóstico, os dois só com `EDEN_BACK_THREAD_STATS`. `docs/env-switches.md` não muda (sem chave nova).

**D4, `3c7a9d3`.** Cabeçalho puro `video_core/draw_end_outcomes.h`: `Outcome` (desenhou; condição falsa; `count` zero;
`instance_count` zero; execução nativa falhada; outro, que é o backend não Vulkan), `ClassifyNative`, `Counters`,
`NoteEnd`/`NoteAccumulated`/`NoteDeferred` e `Report`.
- **Mecanismo local, sem atômico (verificado):** os contadores ficam em `BackStats::DrawThread::draw_end`. A
  `DrawThread` é da thread que prepara draws (`back_thread_stats.h`, nota de posse), e `DrawManager` roda nela: com o
  split, a frente manda o método pelo anel (`Maxwell3D::FrontWrite`, `split.Method`) e a trás chama
  `ProcessMethodCall`; sem o split, é a thread da GPU. O `Report` da mesma thread lê e zera, como os outros contadores
  locais. A linha nova vem logo depois de `Work outcomes`: `Draw ends (D4): drew …/s, returned early (condition false,
  count zero, instance count zero, execution failed, other), inline index among them …/s; instances accumulated …/s;
  deferred draws …/s with … instances/s (… per draw)`.
- **O que conta:** `DrawEnd` vindo do método `draw.end` (`force_draw` falso). Em modo geral ou de índice inline, conta
  pelo que `ProcessDraw` fez (o inline também é contado à parte); em modo de instância, conta como instância acumulada.
  `DrawDeferred` conta o draw diferido e as suas instâncias (`instance_count + 1`, o valor que ele passa a `DrawEnd`). O
  `DrawEnd` forçado do diferido não entra de novo em `ends`.
- **`ProcessDraw` faz o mesmo de antes (verificado na leitura do diff):** passou a devolver o `Outcome`, e as checagens do
  caminho nativo vão por `ClassifyNative` na mesma ordem (`count`, instâncias, execução falhada, backend). A configuração
  do backend só é lida quando as anteriores passam (lambda), como antes. `Other` continua marcando
  `native_execution_failed` e logando o mesmo erro. Os outros chamadores (`DrawArray`, `DrawIndex`, `DrawIndexSmall`)
  ignoram o retorno.
- **Lacuna local decidida:** "outro" é só o backend não Vulkan, o único retorno cedo restante do código. As instâncias
  do diferido entram quando ele é emitido, não quando desenha (o resultado do `ProcessDraw` dele não entra em `ends`).

**D5, `9e34611`.** Cabeçalho puro `video_core/fence_wait_stats.h`: `FenceWork` (fences em voo, operações não
consolidadas, flushes consolidados e não consolidados, marca de coalescência), `IsQuiet`, `Classify` e `Report`.
- **"Quieto"** = nada em voo, nenhuma operação pendente e nenhum flush, consolidado ou não. É a condição do Fritchii
  `fritchii-v5.8.4` (`FenceManager::FencesQuiet`, modo estrito, a que o EXP3 usa para pular o dreno; lido no código de
  lá). A marca de coalescência sozinha não conta, como lá: as operações dela já rodaram. Ela aparece à parte, mesmo assim.
- **Estado no momento da chamada:** `RasterizerInterface::FenceWorkForStats` (virtual com padrão vazio, contado como
  `unknown`; o Vulkan devolve `FenceManager::DiagnosticFenceWork`). Quem lê é a frente, depois do dreno completo e logo
  antes do `ReleaseFences(true)` que ela já chamava: a mesma thread lê o que a chamada seguinte também lê
  (`ShouldWait`, `ShouldFlush`, `uncommitted_operations`, `coalesced_pending`).
- **Fences em voo:** `fences_in_flight_stats`, atômico relaxado, mantido **só com as estatísticas ligadas** (sobe no
  `SignalFence`, com `guard` preso, e desce depois das operações do fence, na thread de fences ou em
  `TryReleasePendingFences`). A fila `fences` não serve: a thread de fences tira o fence dela antes de esperá-lo.
- **O que a espera entregou:** a diferença, entre antes e depois da chamada, de dois contadores que nunca são zerados.
  São alimentados onde os fences terminam: bytes de download escritos na memória do jogo (`buffer_cache.h`, junto de
  `buffer_download_copied_bytes`; `texture_cache.h`, `PopAsyncFlushes`, com o `guest_size_bytes` da imagem ou o tamanho
  do download de buffer) e lotes de flush de queries publicados (`QueryCacheBase::PopAsyncFlushes`, máscara não nula).
  Com a trás drenada, não chega trabalho novo durante a espera.
- **Linha nova**, junto da dos drenos: `Acquire fence waits (D5): quiet …/s, pending …/s (fences in flight, uncommitted
  operations, committed flushes, uncommitted flushes), unknown …/s, coalesced mark …/s; delivered by pending waits …
  download bytes/s and … query batches/s; by quiet waits … bytes/s and … batches/s`. As entregas das esperas quietas
  conferem a própria classificação: o esperado é 0.
- **A espera não muda:** mesma chamada, mesma leitura da palavra, mesmo `acquire_fence_ticks` (o escopo do tempo cobre
  exatamente o de antes).
- **Lacunas locais decididas:** "queries publicadas" conta **lotes** de flush (um por fence com trabalho de query), não
  cada report. Contar cada um pediria mexer nos três `PopUnsyncedQueries` do `vk_query_cache.cpp`. Os bytes de textura
  são os do endereço do jogo (`guest_size_bytes`), não os da cópia não swizzled.

**Testes** (`src/tests/video_core/draw_end_outcomes.cpp` e `fence_wait_stats.cpp`, no `tests.exe` e no
`frame-stats-harness`):
- **D4:** ordem das checagens e nenhuma leitura do backend antes da hora; contadores separados, com o fora de faixa
  contado como "outro"; texto do relatório.
- **D5:** "quieto" campo a campo, inclusive a marca sozinha; classificação com cada motivo e o backend desconhecido;
  texto do relatório.

**Verificação:**
- `frame-stats-harness`, 3 builds (`-O2`, TSan, ASan+UBSan): 74 casos / 5.376 asserções cada (base `fbc8be5`: 68 /
  5.331, conforme a linha do registro de `3012c31`).
- Mutações, por asserção, sobre os cabeçalhos reais:
  - D4, 7 de 7 (troca de `count` e instâncias; backend lido antes da execução falhada; fora de faixa descartado; inline
    não contado; instâncias do diferido perdidas; razão por draw errada; execução falhada ignorada), controle 0 de 1.
  - D5, 7 de 7 (marca contando como pendência; em voo ignorado; consolidados ignorados; desconhecido como quieto;
    motivos trocados; marca perdida; bytes trocados no relatório), controle 0 de 1.
- `query-publication-harness`, que usa o `fence_manager.h` real: `fence.sh` 9 de 9 execuções com 6 casos / 21
  asserções; `run.sh` com saída 0. Ele achou um `#include` que faltava no `fence_manager.h` (o stub de
  `back_thread_stats.h` do harness não traz o `fence_wait_stats.h`); corrigido antes do commit final.
- `msvc-check`: `fbc8be5` → `3c7a9d3`, 6 de 6 verificados, 0 achados; `3c7a9d3` → `9e34611`, 12 de 12 verificados, 0
  achados (com os cabeçalhos do Vulkan e do ffmpeg instalados).

**Custo:**
- **Desligado:** um `Enabled()` (uma carga e um desvio) por `draw.end` e por draw diferido, no caminho de ~390 mil por
  segundo do Ocarina; nenhum `rdtsc` novo. `ProcessDraw` tem os mesmos desvios de antes, mais o valor de retorno. No
  fence, nos caches e no acquire, só desvios sob `Enabled()`.
- **Ligado:** um incremento sem atômico por `draw.end`. O D5 adiciona um atômico relaxado por fence, um por download
  entregue e um por lote de queries, mais a leitura do estado (dois locks dos caches) em ~190 esperas por segundo.
- Não medido; vai na próxima rodada do Ocarina com as estatísticas, como pede `AGENTS.md` 2 para custo desprezível fora
  do caminho de medida.

**Não compilou na nuvem:** `back_thread_stats.cpp`, `vk_rasterizer.cpp`/`.h` e os templates de `buffer_cache.h`,
`texture_cache.h` e `query_cache.h`. Todos passaram pelo `msvc-check`.

**Windows:** Ocarina parado na saída da cabana ~30 s, perfil `base`, com `EDEN_BACK_THREAD_STATS=1`: as linhas
`Draw ends (D4)` e `Acquire fence waits (D5)`.
- **D4:** a soma `drew` mais os retornos cedo deve bater com os `draw.end` em modo geral; com `draws/s`, diz se os pares
  são instâncias acumuladas ou retorno cedo (decide o desenho de C-2).
- **D5:** quantas esperas são quietas (quanto de C-1 é seguro) e se as quietas entregam 0.

```text
Item: D4 e D5. Commits: `fbc8be5..9e34611` (2 commits). Relato: `ocarina-walk-design.md` 31.
Harnesses: frame-stats-harness: 74 casos / 5.376 asserções, 3 builds; query-publication-harness: fence.sh 9/9 (6 casos / 21 asserções), run.sh saída 0.
Mutações: D4 7 de 7 e D5 7 de 7 derrubadas por asserção; controle 0 de 1 em cada.
msvc-check: 3c7a9d3: 6 file(s): 6 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 9e34611: 12 file(s): 12 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: back_thread_stats.cpp, vk_rasterizer.cpp e .h, templates de buffer_cache.h, texture_cache.h e query_cache.h (todos no msvc-check).
Só o Windows confirma: as linhas "Draw ends (D4)" e "Acquire fence waits (D5)" no Ocarina parado na saída da cabana.
Custo esperado: um Enabled() por draw.end (~390 mil/s no Ocarina) desligado; ligado, um incremento sem atômico por draw.end; não medido.
Lacunas locais decididas: "outro" = backend não Vulkan; instâncias do diferido na emissão; queries contadas por lote de flush; bytes de textura pelo tamanho no jogo.
Parei por: fim da entrega.
```


## 32. Parecer do diff de D4 sobre `a34ce4a` (revisor, 2026-11-12)

**Veredito: aprovado. [B] abertos: nenhum.** Peça: `3c7a9d3`, contra o pedido 30 e o relato 31; D5 tem parecer
separado em 33. Sem alteração de código pelo revisor.

**Fidelidade (verificado por leitura):** `draw_manager.cpp`, `DrawEnd` conta o resultado depois de `ProcessDraw`,
separa o inline e a acumulação de instâncias; `force_draw` impede contar o diferido novamente como método `draw.end`.
`DrawDeferred` soma exatamente as instâncias que passa a `DrawEnd`. A declaração em `maxwell_3d.h` acompanha o retorno
novo. `ProcessDraw` mantém `UpdateTopology`, `NoteDrawCondition`, a condição de execução e a chamada ao rasterizador;
os retornos nativos mantêm a precedência count/instâncias/execução falhada/backend, inclusive o erro e a marca de falha.
Os demais chamadores ignoram o resultado como permitido. O predicado e o retorno novo também rodam com stats desligado;
não há relógio novo. Contadores pertencem à `BackStats::DrawThread`; `Report` copia e zera pela posse já existente.
O teste puro protege a classificação e os acumuladores, não a fiação do método real; esse limite está no relato.

- **[D] Walk-D9 — custo por método ainda sem medida (verificado no diff; tamanho do efeito é hipótese).**
  A justificativa de 31 para adiar medida como custo fora do caminho quente não se aplica ao D4: é precisamente o
  caminho de ~390 mil métodos/s que limita o Ocarina. Desligado ficam `Enabled()`/desvio e a mudança de retorno/checagens;
  ligado o caso geral soma um contador, o inline soma dois e o diferido atualiza número e soma de instâncias.
  Alternativa: incluir comparação na mesma vista parada com a base `fbc8be5`, stats nos dois braços, draws por quadro
  comparáveis e método do `perf-ledger.md` 0; qualificar também o desligado quando houver medida dele. Os números
  novos sozinhos não demonstram custo. Sem custo medido acima do orçamento, isso é [D], não bloqueante.
- **Fora do diff:** nada.

**Rodou:** só leitura do pedido, relato, diff completo, chamadores/posse e testes; `git diff --check` com
`core.whitespace=cr-at-eol` (limpo; as seis linhas CRLF novas do texture cache são preservação de formato).
**Não rodou:** nenhuma repetição dos harnesses, sanitizers, mutações e msvc-check já relatados em 31 e no registro
`3c7a9d3`/`9e34611`; contagem relatada conferida: FrameStats 74 casos / 5.376 asserções, três builds, D4 7/7 mutações,
controle 0/1. Sem build/link Vulkan ou MSVC, jogo ou A/B; a nuvem não roda a cena.

## 41. Pré-revisão do planejador sobre 38 (C-2) e 39 (P-2a), e fechamento para o codador (2026-11-13; sobre `5f2da56a`)

**O que é isto:** o usuário pediu que o planejador faça uma pré-revisão e avance sem esperar o revisor. Não substitui a
revisão: os dois itens continuam **pendentes do revisor antes do `main`** (`docs/inbox/reviewer.md` 12 e 14), e o código
que sair deles entra no `dev` marcado assim.

### 41.1 C-2 (seção 38): conferido no código, um requisito a mais

- **Verificado (`draw_manager.cpp`):** no modo `Instance`, um `draw.end` sem `force_draw` só roda a estatística D4;
  `vertex_buffer.first/count` caem no `break`; o modo só sai de `Instance` em `DrawBegin` com `First` (vira `General`) e em
  `SetInlineIndexBuffer` (vira `InlineIndex`). `DrawDeferred` zera a contagem e **não** muda o modo, então um `draw.end`
  depois de um draw diferido continua sem efeito. `DrawArrayInstanced` também põe o modo em `Instance` sem a frente saber:
  o erro é para o lado seguro (a frente manda um `draw.end` que a trás ignora).
- **Verificado (`maxwell_3d.cpp`, `FrontRunMacro`):** as macros nativas rodam na frente e escrevem por `FrontWrite`; a
  frente vê todo `draw.begin` delas.
- **O lado perigoso é um só:** a frente achar que está no laço e a trás não. **Requisito novo (fecha o risco listado em 38):**
  `instance_loop` só fica verdadeiro por um `draw.begin` `Subsequent` que a própria frente interpretou e mandou; **qualquer
  entrada que a frente manda sem interpretar** (método a partir de `NUM_REGS` em `FrontCallMultiMethod`, macro executada na
  trás se existir caminho, troca de canal ou de motor, reinício do estado da frente) põe `instance_loop` em falso. O codador
  lista esses pontos na entrega; se achar um em que não dá para saber, para.
- **`is_last_call`:** o descarte de mesmo valor que já existe para métodos não executáveis já deixa de mandar escritas com
  `is_last_call`; o codador confirma que nenhum consumidor da trás depende dele para os três métodos.
- **D4:** a frente conta os `draw.end` pulados num contador próprio (atrás de `BackStats::Enabled()`), e a linha D4 ganha
  "not sent by the front"; a soma com "instances accumulated" continua comparável com as partidas antigas.
- **Classe e teste:** como em 38. O oráculo do teste é uma réplica mínima da máquina de modos do `DrawManager` (começo,
  fim, índice inline, draw diferido), não o arquivo real, que não compila na nuvem; a réplica cita as linhas que copia.

**Desenho fechado de C-2:** seção 38 com os quatro pontos acima.

### 41.2 P-2a (seção 39): mecanismo trocado por um mais simples e exato

- **Achado da pré-revisão (verificado em `texture_cache.h` `JoinImages` e `image_base.cpp` `AddImageAlias`):** a referência
  **prevê** a cópia porque lá o envio vem antes dos aliases. `AddImageAlias` só mexe em metadados (`aliased_images` das duas
  imagens); entre o envio e o laço que registra os aliases, nada lê `aliased_images` da imagem nova (`RefreshContents`,
  `ScaleUp`/`ScaleDown` e `InvalidateScale` não leem; `can_rescale` é calculado antes).
- **Mecanismo novo, que substitui os passos 1 e 3 de 39:** os dois laços que registram os aliases (direita e esquerda) e o
  de `join_bad_overlap_ids` sobem para **antes** da decisão de envio. A decisão usa o predicado de D1 sobre as cópias
  **reais** (`AliasCover::WritesWholeImage`, com as condições do laço de cópias em `IsCopied`). Não há previsão nem envio
  tardio. O passo 2 de 39 (como a imagem sai sem envio) e o 4 (contadores) ficam.
- **O codador confirma antes de mover, e para se falhar:** nada entre a posição nova e a antiga lê `aliased_images`,
  `overlapping_images` nem as flags `Alias`/`BadOverlap` da imagem nova ou dos aliases (inclusive dentro de `RefreshContents`,
  `UploadImageContents`, `TrackImage`, `TransitionImageLayout` e do runtime do Vulkan).
- **Ordem com o clear:** o clear que cobre (7.10.11) decide primeiro, como hoje; `receives_contents` não muda.
- **Estatística D1 (`NoteJoinForStats`):** passa a separar "enviado" de "pulado por cópia que cobre".
- **Teste:** o predicado já tem casos no `clear-cover-harness`; entram os da decisão nova (um alias copiado que cobre: pula;
  alias com CPU modificado, sem cópia segura, com amostras diferentes, menor que a imagem, formato diferente, mais níveis:
  envia) e a mutação "pular com qualquer alias".

**Desenho fechado de P-2a:** seção 39 com 41.2 no lugar dos passos 1 e 3.

## 43. Relato: P-2a implementado (subagente codador, conferido pelo planejador; 2026-11-13; `0cd4d43c`, `a7d8fd81`)

**Sem revisão do revisor: pendente antes do `main`.** Desenho: 39 com 41.2.

- **`0cd4d43c` (código do emulador, reordenação pura):** em `JoinImages`, os laços que registram os aliases e o de
  `join_bad_overlap_ids` rodam antes da decisão de envio (continuam depois da deleção de `join_ignore_textures`).
- **`a7d8fd81` (código do emulador, o pulo):** `AliasCover::DecideUpload` (`alias_cover.h`) decide entre enviar, pular pelo
  clear que cobre (como antes, com prioridade) e pular porque uma cópia de alias escreve a imagem inteira;
  `JoinHasWholeAliasCopy` monta as entradas do predicado de D1 sobre as cópias reais. Contadores novos na linha D1
  ("Upload skipped, a whole alias copy covers it").
- **Acréscimo do subagente, aceito:** não pula quando a imagem nova tem decodificação assíncrona (esse envio chega depois
  das cópias e as sobrescreveria).
- **Lido para provar a reordenação (relato):** `IsCreatedByCoveringClear`, `RefreshContents`, `UploadImageContents`, as filas
  assíncronas, `TrackImage`, `ScaleUp`/`ScaleDown`/`InvalidateScale`, a ordenação das cópias, `Image::ScaleUp/Down` do
  Vulkan; nenhum lê `aliased_images`, `overlapping_images`, `Alias`, `BadOverlap` nem `IsRescalable`. As condições de
  `IsCopied` equivalem às do laço de cópias.
- **Rodou (subagente):** `clear-cover-harness` 70 casos, 2.388 asserções (`-O2` e ASan+UBSan); 143 mutações derrubadas,
  5 novas; `msvc-check` 0 achados; a instância do Vulkan (`vk_texture_cache_base.cpp`) passou num `clang -fsyntax-only`.
  **Conferência do planejador:** leitura do diff de `JoinImages`, de `JoinHasWholeAliasCopy` e de `DecideUpload`; CRLF
  preservado em `texture_cache.h`.
- **Não compila na nuvem:** `back_thread_stats.cpp` (só sintaxe), a instância do OpenGL (falta `glad`).
- **Rodada:** `windows-pending.md`, linha "P-2a".

## 44. Parecer dos desenhos e diffs C-2/P-2a sobre `84d19a3` (revisor, 2026-11-14)

**Veredito:** C-2 e P-2a `aprovado`. [B] novos abertos: nenhum. Caixa 12/14; fechamentos 38+41.1 e 39+41.2;
relatos 42/43. Partes independentes; os dois padrões continuam selecionáveis pelas chaves de S16.38.

(Verificado por leitura) C-2 só pula valor repetido com sombra preservada e sink vazio; modo Instance só é
acreditado depois de draw.begin interpretado. Multi-método, chamada de macro que consome sink e bind do motor
atualizam/resetam a crença. O draw.end pulado fica contado na frente. O novo tracker conserva o caso inseguro
como envio, não como descarte. P-2a registra aliases antes da decisão; usa cópias reais, segurança, níveis,
camadas, formato e amostras, preserva clear cobridor e não pula upload assíncrono. `AddImageAlias` só muda os
metadados conferidos e o runtime de escala não os lê no trecho movido. CRLF de texture_cache.h preservado.

- **[D] Walk-D12:** leitura favorável não é medida de ganho. Usar os contadores de C-2 e P-2a e o tempo de quadro
  no lote Windows já previsto, com as políticas de retorno; nenhum novo ensaio exclusivo pedido.
- **[D] Walk-D13:** réplica do draw manager no teste de C-2 não cobre a fiação inteira. Conservar no relato o
  limite do oracle e conferir resets quando mudar um caminho que passe métodos sem a frente interpretá-los.
- **Fora do diff:** a cópia de registradores da frente pode ficar velha em rebind como MAXWELL_B, como já relatado
  em 42; o reset do tracker reduz o risco de C-2 mas não conserta essa condição herdada. Continua hipótese sem
  ocorrência de jogo; não há nova evidência para bloquear estes diffs.

**Rodou:** só leitura, incluindo chamadores e copy loop. Conferidos os relatos: C-2 6 casos dirigidos + 400 sementes,
8 mutações; P-2a 70 casos/2.388 asserções, 143 mutações. **Não rodou:** esses testes já relatados, templates de
produto, MSVC, jogo ou A/B. Próximos ids: Walk-B9/D14.
