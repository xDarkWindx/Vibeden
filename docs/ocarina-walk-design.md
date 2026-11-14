# Ocarina andando: desenhos e pré-desenhos (P-1 a P-5, D1 a D3)

Desenhos dos passos do plano de `perf-ledger.md` 2, "Plano do quadro andando do Ocarina". A evidência está em
`gpu-contract-inventory.md` 7.10.28 a 7.10.31 e em `perf-ledger.md` 2 ("P-3 refinado"). Escrito pelo planejador em
2026-11-11, sobre `cf8f507`. Linhas de código citadas valem nesse commit.

**Ordem do trabalho de desempenho:** `perf-ledger.md`, "Mapa de desempenho" (lugar único da ordem, 2026-11-12). Este doc guarda os desenhos e o estado de cada item no quadro abaixo.

| Item | O quê | Estado | Quem age | Seção |
| --- | --- | --- | --- | --- |
| P-1 | relógio de GPU em nanossegundos para canal nativo, como política L4 | `aprovado`; padrão `nanoseconds` **confirmado pelo usuário em 2026-11-12**; rodada em `gpu-contract-inventory.md` 7.10.33 (a hipótese de estabilizar a sombra não se confirmou); falta a imagem do FE e o Pokopia | usuário | 9.1, 13, 15 |
| D1 | diagnóstico de imagens novas e tamanhos recriados | `aprovado`; Walk-B3 fechado no parecer 19; falta a rodada do Windows com o delta | usuário | 9.2, 13.2, 15 a 17, 19 |
| D3 | diagnóstico de escritas repetidas aplicadas | `aprovado`; diff em 15, custo ligado devido no Windows | usuário | 9.3, 13.3, 15 |
| D2 | diagnóstico que decide P-3 | `aprovado`; Walk-B5 fechado no parecer 28; linhas corrigidas a conferir no Windows | usuário | 26, 27, 28 |
| Janela | janela do FrameStats como opção de Debug, padrão 4 s | `aprovado`; Walk-B6 fechado no parecer 29; UI/erro no arquivo a conferir no Windows | usuário | 26, 27, 29 |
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

## 1. P-1: relógio de GPU em nanossegundos para canal nativo (rascunho; classe contrato)

Classe contrato: muda o padrão do tempo que todo título nativo do Switch 2 lê (os quatro jogos de referência).

### 1.1 Problema verificado

- **Verificado (`video_core/gpu.cpp`, `GPU::Impl::GetTicks`):** o timestamp é `CoreTiming::GetGPUTicks()` dividido por
  `GpuClockMultiplier` (1, 256 em `Boost`, 512 em `Overclock`). `Boost` é o padrão (`settings.h`, `gpu_clock`) e o
  valor das partidas medidas. Os consumidores são `QueryCacheBase::CounterReport` (`query_cache/query_cache.h`, dois
  `impl->gpu.GetTicks()`), `Maxwell3D::StampQueryResult` (`engines/maxwell_3d.cpp`) e os rasterizadores OpenGL e nulo.
  Não há distinção para canal nativo.
- **Referência (lida: diffs e mensagens; grau: afirmação do fork, não medida aqui):** zortos `2940d9fab` (#84) e
  `01ee235c1`, presentes no Fritchii desde a tag `fritchii-v5.7` (`video_core/gpu_timestamp.h`). "Switch 2 titles read
  report timestamps as nanoseconds and calibrate them against CPU time"; "Ocarina of Time sizes its dynamic resolution
  from GPU marker durations within a frame". Lá: nanossegundos do `CoreTiming` para título nativo; `Boost` e
  `Overclock` dividem por 4 e 16 só o tempo desde o último present.
- **Medido (uma partida por braço, `gpu-contract-inventory.md` 7.10.29 a 7.10.31):** aqui o lado da sombra de resolução
  dinâmica varre de 1.343 a 1.915 (70% a 100%) e criamos 140 a 210 imagens por segundo andando; no Fritchii o lado fica
  entre 1.356 e 1.375 e são 30 a 137 imagens por 600 quadros.
- **Medido depois do rascunho (P-0, `gpu-contract-inventory.md` 7.10.32, uma partida por braço):** só trocando
  `GPU Clocks` de `Boost` para `Normal`, as criações caem de 6,9 para 1,9 por quadro e a média andando vai de 25,7 a
  31,9 FPS. A sombra ainda varre a faixa, mais devagar: `Normal` aqui são ticks (0,6144 por ns), sem a âncora no
  present.
- **Hipótese que o item testa:** com o relógio da referência a escala para de varrer, como no Fritchii. O que a
  decide: os tamanhos distintos e as criações por quadro de D1, nos dois braços da política e com `GPU Clocks` em
  `Boost` e em `Normal` (1.5).
- **Contexto (usuário, 2026-11-11):** a lógica do Ocarina anda um passo por quadro, no console e no Fritchii: a 60 FPS o
  jogo tem a velocidade certa, abaixo disso fica em câmera lenta. A resolução dinâmica existe para o jogo segurar os 60.

### 1.2 Mecanismo

Porte próprio de zortos `2940d9fab` e `01ee235c1` (o commit e o arquivo citam repositório e SHA).

1. **Cabeçalho puro novo, `src/video_core/gpu_timestamp.h`** (namespace `Tegra`, sem estado, testável na nuvem):
   - `NativeClockDivisor(Settings::GpuClock)`: 1 em `Normal`, 4 em `Boost`, 16 em `Overclock`;
   - `ReadGpuTimestamp(const Timing& timing, bool native_ns, Settings::GpuClock clock, u64 present_ns)`, gabarito em
     `Timing` (o teste passa um relógio falso):
     - com `native_ns`: `now = timing.GetGlobalTimeNs()`; se `now <= present_ns`, devolve `now`; senão devolve
       `present_ns + (now - present_ns) / NativeClockDivisor(clock)`;
     - sem `native_ns`: o de hoje, `timing.GetGPUTicks()` dividido por 1, 256 ou 512.
2. **`GPU::Impl` (`video_core/gpu.cpp`):**
   - `std::atomic<u64> present_ns{0}`, gravado em `RendererFrameEndNotify` com `CoreTiming::GetGlobalTimeNs()` (o
     chamador é o fim de `RendererVulkan::Composite`, `renderer_vulkan.cpp`; OpenGL e nulo também chamam);
   - `std::atomic<bool> native_channel_seen{false}`, ligado em `InitChannel` quando o canal tem
     `Control::ChannelState::native_abi` (posto em `nvhost_gpu::OnOpen` por `UsesNativeAbi()`). Nunca desliga na
     sessão; o `GPU::Impl` é recriado por partida;
   - `GetTicks()` passa a chamar `ReadGpuTimestamp(system.CoreTiming(), native_channel_seen && política,
     gpu_clock, present_ns)`. A assinatura e os chamadores não mudam.
3. **Política L4, `core/policy_registry.h`:** entrada `native_gpu_time`, limite `Process`, sem apelido de variável:
   - `nanoseconds` (padrão): o item 1 para canal nativo;
   - `legacy-ticks`: o comportamento de hoje para todos.
   O `Snapshot` ganha o campo; `docs/env-switches.md` e o `tools/policy-harness` entram no mesmo commit.
4. **Log (`AGENTS.md` 5.6):** além da linha `[Policy] effective`, uma linha `LOG_INFO`, uma vez por partida, quando o
   primeiro canal nativo é iniciado: o modo efetivo, o valor de `GPU Clocks` e o divisor.

**Dono, thread, lifetime, erro.** Dois atômicos no `GPU::Impl`, leitura e escrita relaxadas. `GetTicks` é chamado da
thread que publica o report (a de fences ou a produtora), `RendererFrameEndNotify` da thread que compõe: nenhum lock, nenhuma
espera, nenhuma alocação. Não há caminho de erro: valor de política inválido já é erro do registro.

**Propriedades que o cabeçalho garante (e os testes cobram):** (a) com `native_ns`, o valor nunca passa de `now`;
(b) fica atrás de `now` menos que `now - present_ns`; (c) não decresce quando `now` e `present_ns` avançam (no present,
o valor salta de `p1 + (p2 - p1)/d` para `p2`, que é maior ou igual); (d) `Normal` devolve `now` exato.

### 1.3 O que não muda, e o que muda para o jogador

- **Não muda:** título do Switch 1 (canal sem `native_abi`): ticks divididos por 1, 256 ou 512; o momento em que o
  timestamp é tirado (a publicação do report); o padrão `Boost`; a opção `GPU Clocks` no menu.
- **Muda para título nativo:** as durações de GPU que o jogo calcula passam a ser reais, divididas por 4 em `Boost`.
  O jogo volta a controlar a própria resolução: com o emulador lento ele pode **baixar a resolução**, como no console.
  `Overclock` (por 16) segura a resolução mais alta; `Normal` é o tempo exato. É a opção que o jogador já tem, agora
  com efeito definido. A descrição da opção (`qt_common/config/shared_translation.cpp`) ganha uma frase sobre isso.
- **Volta ao comportamento de hoje:** `EDEN_POLICY=native_gpu_time=legacy-ticks`.

### 1.4 Aproveitar a obra

Área: relógio da GPU. `perf-ledger.md` 6 não tem outro item nessa área (a linha deste porte entrou em 6.1). `CPU Clocks`
(`fast_cpu_time`) é outro relógio e fica fora. Nada entra junto além do lote D1 a D3 (seção 2), em commits próprios.

### 1.5 Testes e medidas

- **Nuvem, cabeçalho puro** (forma do harness é do codador; ampliar um existente se couber): legado em 1, 256 e 512;
  nativo em `Normal`, `Boost` e `Overclock`; `now <= present_ns`; sequência com `now` e `present_ns` crescentes
  conferindo (a) a (d); `native_ns` falso com a política em `nanoseconds` (canal não nativo fica no legado).
  **Mutações, cada uma derrubando caso por asserção:** divisores trocados; sem a guarda `now <= present_ns`; dividir
  `now` inteiro em vez do intervalo desde o present; caminho legado para nativo; política ignorada.
- **Nuvem, política:** casos do `policy-harness` para a entrada nova (padrão, os dois modos, modo inválido).
- **Windows, um build, dois perfis no mesmo dia, braços alternados:** `base` (padrão novo) e `legacy`
  (`EDEN_POLICY=native_gpu_time=legacy-ticks`), todos com `EDEN_BACK_THREAD_STATS=1`:
  - **Ocarina**, `Bc3`, 15 s parado e 2 a 3 min andando na cabana, nos dois braços com `GPU Clocks` em `Boost` e, no
    braço novo, também em `Normal` (três partidas): tamanhos distintos da sombra e imagens criadas e envios por
    segundo (D1), contra os números de 7.10.32; quedas por minuto, `1% low` e média; a resolução que o jogo escolhe (olho do usuário e
    os tamanhos dos alvos em D1);
  - **FE** na praça, **Bananza** na caverna, **Pokopia**: abre, imagem igual, quadros contra o braço `legacy`. Todos
    são nativos: a mudança os alcança.
- **Custo esperado:** nenhum por draw. Um `load` atômico a mais por timestamp e um `store` por quadro.

### 1.6 O que derrubaria

Um jogo de referência que quebra, ou perde resolução sem ganho de quadro em `Boost`; o Ocarina com `nanoseconds` e
`Boost` criar tantas imagens por quadro quanto o legado em `Normal` (1,9) ou mais, sem ganho de quadro (a hipótese da
âncora cai e fica **retirada**; o padrão volta a `legacy-ticks` e o contorno `Normal` continua valendo); custo acima
do orçamento no FE.

### 1.7 Perguntas ao revisor

1. A marca de "título nativo" por GPU (um canal com `native_abi` já iniciado) basta, ou algum título mistura canais e
   pede a decisão por canal no ponto do report?
2. `native_abi` já está posto quando `InitChannel` roda (`nvhost_gpu::OnOpen` contra a alocação do GPFIFO)? Se a ordem
   não for garantida, onde ligar a marca?
3. No nosso split, o timestamp do report "final na criação" é tirado na thread produtora, antes de a GPU do host
   terminar (`CounterReport`, ramo `is_synced`). A referência tem o mesmo caminho? Isso muda o que as durações medem?
4. A política L4 com o padrão novo já no `dev` cabe em `AGENTS.md` 4 (o A/B fica devido antes do `main`)?

## 2. Lote de diagnóstico D1 a D3 (especificação; classe localizada; no mesmo build de P-1)

Tudo sob `BackStats::Enabled()`, um commit por diagnóstico, cada um com a interferência dita no relatório ou no relato
(`AGENTS.md` 5.9). Linhas novas no relatório de `back_thread_stats.cpp`; `tools/perf-report` não precisa lê-las agora.

**D1, por que a imagem nova foi enviada** (decide P-2 e a hipótese de P-1). Em `TextureCache<P>::JoinImages`
(`texture_cache/texture_cache.h`, o bloco depois de "TODO: Only upload what we need") e em `IsCreatedByCoveringClear`.
Só para imagem nova com 1 MiB ou mais de bytes do jogo. Por intervalo, em contagem e KiB:
- enviadas e não enviadas, por caminho (alvo criado em clear, textura amostrada, outro);
- nos alvos de clear não cobertos, o motivo de hoje (`ClearCover::Verdict`) **separado por tipo de formato** (cor,
  profundidade, profundidade com estêncil);
- das enviadas: quantas tinham cópia em `join_copies_to_do`; e quantas tinham **uma cópia que escreve a imagem inteira**.
  O predicado vai num cabeçalho puro novo (por exemplo `texture_cache/alias_cover.h`), com teste e mutações, porque P-2
  vai usá-lo. Definição, pelo Eglantine `7795aac2a` (`writes_whole_image` e `alias_copy`): cópia de alias; origem 2D,
  mesmo formato, mesmas amostras, modificada pela GPU, não modificada pela CPU, `IsSafeGpuCopy`; para cada nível da
  imagem nova, uma cópia com origem no destino `(0,0,0)`, camada base 0, todas as camadas e extensão em blocos maior ou
  igual à do nível;
- **tamanhos distintos** criados no intervalo no endereço mais recriado: quantos, o menor e o maior lado.
Interferência: nenhuma leitura de memória do jogo; um laço sobre as cópias já calculadas, só para imagem de 1 MiB ou mais.

**D2, o pior quadro do intervalo** (decide P-3). Acumuladores por quadro, zerados no present (`FrameStats::OnPresent`,
chamado no fim de `RendererVulkan::Composite`): milissegundos e contagem de `PipelineCache::BuildNewGraphicsPipeline`
na thread de trás (separando o que acabou recusado), traduções enfileiradas e adotadas, milissegundos de envio (os da
métrica 13), imagens criadas. No relatório: a duração do pior quadro do intervalo e os acumuladores **desse quadro**; e
quantos quadros do intervalo passaram de 40, 50 e 100 ms (a contagem de quedas passa a existir no log). Uma linha por
partida no fim: recusas de `CreateGraphicsPipeline` por classe de mensagem e **quantas combinações distintas de
programas** (`unique_hashes`) estão atrás delas. Interferência: dois carimbos de relógio por pipeline novo.

**D3, o que há no `other busy`** (decide P-4). No consumo do anel (`GpuSplit`, laço da thread de trás, e
`Maxwell3D::CallMethod`): das escritas de macro do intervalo, quantas **repetem o valor que o registrador já tem**, com
os dez métodos mais repetidos (número do método e contagem); e a mesma conta para as escritas diretas. Interferência:
uma comparação e um incremento por escrita, só com as estatísticas ligadas; dizer o custo medido no FE (as estatísticas
já custam até ~0,5 FPS lá).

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

## 8. Parecer do desenho de P-1 e D1 a D3 sobre `76b68a59` (revisor, 2026-11-11)

**Veredito: P-1 aprovado; lote D1 a D3 bloqueado por Walk-B1 e Walk-B2**, ambos em D2. Alcance: seções 1 e 2;
as seções 3 a 6 foram lidas só para conferir as decisões que os diagnósticos precisam alimentar, não revisadas
como desenhos. A prioridade é adequada: a rodada P-0 sustenta investigar o relógio antes de reestruturar caches;
não prova ainda o ganho da política com âncora no present. A L4 é o lugar da escolha de tempo, sem regra por título.

**Respostas a 1.7, conferidas no código.**
1. A marca global é coerente com a escolha por sessão/título, como a referência usa `g_nx2_ampere`; não é seleção
   por canal do report. `UsesNativeAbi` depende do processo da sessão NVDRV (`UsesPAuthReturns`), não do nome/ID do
   jogo. Não há no código uma prova de que nunca coexistam canais de ABIs diferentes: a limitação está em Walk-D2.
2. `nvdrv::Module::Open` registra o fd e chama `OnOpen`; esse insere a sessão antes de consultar `UsesNativeAbi` e
   escrever `native_abi`. As inicializações normal, adiada e de TSG chamam `GPU::InitChannel` depois disso;
   `ChannelState::Init` não zera o campo. Ler a marca ali atende à ordem do caminho atual.
3. A referência fixada `Frizti/Fritchii 4f5c5314` lê `GetTicks` ao publicar o report (`ReportOperation` e caminho
   imediato de payload). Aqui `CounterReport` também lê ao publicar; `SignalFenceCoalesced` chama a operação na
   produtora no modo relaxado e a adia nos modos mais exatos. O fork tem diferenças de fences e de elegibilidade,
   portanto não se afirma equivalência completa desses mecanismos. O timestamp não é medição por query de tempo
   da GPU do host: o porte corrige unidade/escala do relógio observado pelo jogo e mantém a concessão atual.
4. O padrão experimental no `dev`, legado selecionável e A/B devido antes do `main` cabem em AGENTS 4/4.1. Há
   evidência de custo no jogo (P-0 e 7.10.31/32), rollback e critérios de derrubada. O teste por jogo e a perda de
   resolução sem ganho não podem ser substituídos só por uma melhora da média do Ocarina.

**Diagnósticos: bloqueantes juntos.**
- **[B] Walk-B1 — D2 deixa sem contrato a passagem entre quem acumula e quem fecha o quadro.**
  `BuildNewGraphicsPipeline` e os envios instrumentados rodam na GPUBack; `FrameStats::OnPresent` é chamado no
  `Composite`, cujo dono não se presume ser GPUBack (inventário 7.8). O mutex de `FrameStats::Hub` protege apenas
  os dados dele, não contadores novos externos. O texto manda zerá-los no present sem definir publicação/snapshot,
  término de evento que atravessa a fronteira, leitura do pior pacote pelo relatório ou fim de sessão.
  **Fecha quando:** explicitar dono e protocolo sem corrida para acumuladores, fechamento, publicação do pacote
  imutável e reset de sessão; usar a mesma fronteira temporal do FrameStats. Dizer se é trabalho da CPU no intervalo
  entre presents ou trabalho associado a um frame emulado: o pipeline adiantado não permite confundir os dois.
  Cobrir evento atravessando present, publicação concorrente e sessão nova; nenhuma consulta aos caches por outra
  thread. D2 é contrato por esse efeito, mesmo sendo só diagnóstico e desligado por padrão.
- **[B] Walk-B2 — o relatório de D2 não fornece o total que decide P-3.** A seção 3 decide pelo tempo das tentativas
  recusadas por minuto (limiar ~5 ms), mas D2 publica só os acumuladores do **pior quadro** e, ao fim, contagens e
  programas distintos. Descartar os pacotes dos outros quadros perde esse total: dois trechos podem ter o mesmo
  pior quadro e quantidades/tempos muito diferentes de traduções recusadas nos demais.
  **Fecha quando:** acrescentar soma de duração e número de tentativas recusadas sobre o trecho/intervalo, com
  duração observada e regra de recorte da carga, para obter ms/min; manter também a associação ao pior intervalo.
  Conferir a conservação do total entre quadros e a inclusão de uma tentativa que não esteja no pior quadro.

**Deixas para o fechamento.**
- **[D] Walk-D1 — precisão das propriedades do relógio.** A fórmula é fiel a `gpu_timestamp.h` da tag e evita
  overflow somando no máximo `now`. Mas a desigualdade estrita de 1.2(b) não vale com truncamento: `now=1`,
  `present=0`, divisor 4 retorna 0, atraso 1 igual ao intervalo. Com `now<=present`, é outro domínio. Escrever
  `0 <= now - resultado <= now - present` quando `present<=now`, resultado `now` no outro ramo; a monotonicidade
  pressupõe modo/divisor fixo. Incluir esses limites nos casos, sem mudar a fórmula do porte.
- **[D] Walk-D2 — a marca é do título, não do canal individual.** Depois do primeiro canal nativo, um canal
  não nativo na mesma GPU também verá nanossegundos. Declarar e testar essa regra de sessão; se o requisito for
  legado para cada canal não nativo, a assinatura global de `GetTicks()` não basta: capturar origem do report,
  inclusive para publicação adiada. Não selecionar pela engine atualmente ligada na thread de fences.
- **[D] Walk-D3 — D3 deve observar o valor efetivamente aplicado.** No anel, métodos sem execução imediata vão
  para `method_sink`; `ConsumeSinkImpl` aplica os pares depois, e `ProcessShadowRam` pode substituir o argumento.
  Comparar na entrada do anel ou antes de consumir o sink pode contar errado. Fixar a observação antes da escrita
  efetiva em `ProcessDirtyRegisters` (ou equivalente), preservando origem macro/direta e denominadores, sem contar
  duas vezes. Repetir valor não prova ausência de efeito do método: a filtragem semântica continua obrigação de P-4.

**D1/D3 e a decisão seguinte:** D1 separa cobertura por clear de cobertura por cópia e por formato, suficiente
para triar P-2 com um predicado conservador. O teste do predicado não autoriza pular uploads neste lote. O tamanho
mais recriado mostra variação de alvos, não o tempo real da GPU; deve ser interpretado junto de quadro/qualidade de
P-1. D3, com Walk-D3, fornece proporção e concentração para o limiar de P-4, mas não decompõe em tempo todo o
`other busy`. Os três diagnósticos têm custo desligado/ligado a declarar; custo do FE continua devido.

**Rodou:** só leitura de desenho, evidências citadas, código local e `gpu_timestamp.h`/`gpu.cpp`/query cache da
referência no SHA fixado; `git diff --check`. **Não rodou:** build, harness, mutações, jogo ou A/B novos (rascunho);
nenhuma validação relatada foi repetida. Fórmula e caminhos são verificados por leitura; ganhos de P-1 e a hipótese
sobre a resolução seguem por medir. Nenhum código foi alterado pelo revisor.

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

## 10. D2 refeito: delta de Walk-B1 e Walk-B2 (planejador, 2026-11-11; sobre `547e13f`; volta ao revisor)

Os dois bloqueantes são aceitos. Esta seção substitui o parágrafo "D2" da seção 2.

- **O que D2 mede (Walk-B1):** trabalho de CPU da thread que constrói pipelines e envia imagens, **no intervalo entre
  dois presents consecutivos**. Não é trabalho associado a um quadro emulado: um pipeline adiantado conta no intervalo
  em que a construção **termina**.
- **Dono e protocolo (Walk-B1):** os acumuladores do intervalo aberto, o pacote do pior intervalo e os totais ficam
  **dentro do hub de quadros** (`frame_stats.h`, o `Hub` que já tem relógio e mutex como gabarito), protegidos pelo
  mesmo mutex que protege o fechamento do quadro. Três operações, todas sob esse mutex:
  1. `NoteWork(tipo, duração)`: chamada pela thread que fez o trabalho, **ao fim** de cada evento (construção de
     pipeline, com o desfecho: construído, recusado, enfileirado; envio de imagem); soma no intervalo aberto e nos
     totais. Passa só valores; nenhuma consulta a cache por outra thread;
  2. o fechamento do quadro (o que `OnPresent` já faz): fecha o intervalo com a mesma fronteira temporal do
     FrameStats, compara com o pior do período de relatório, guarda uma **cópia imutável** do pior e zera o aberto;
  3. a leitura do relatório: copia o pior pacote e os totais do período, e zera os dois.
  Evento que atravessa um present conta inteiro no intervalo em que termina (dito no relatório). Sessão nova: o início
  de sessão do hub zera aberto, pior e totais. Custo: um lock por evento, só com as estatísticas ligadas; os eventos são
  poucos por quadro (pipelines novos e envios).
- **O que sai no relatório (Walk-B2):** por período de relatório: (a) **totais**: tentativas de pipeline por desfecho,
  com contagem e milissegundos somados; envios, com contagem e milissegundos; a duração observada do período e os
  quadros fechados nele; (b) o **pior intervalo** do período: duração e os mesmos acumuladores só dele; (c) quantos
  intervalos do período passaram de 40, 50 e 100 ms. No fim da partida: recusas de `CreateGraphicsPipeline` por classe
  de mensagem e quantas combinações distintas de programas (`unique_hashes`) estão atrás delas.
  **Como se chega a ms por minuto (a regra de P-3a):** somam-se os totais dos períodos do trecho jogado, pela mesma
  janela usada para os quadros (`AGENTS.md` 7: carga fora), e divide-se pela soma das durações observadas.
- **Testes (no `frame-stats-harness`, com o relógio falso e o build com TSan que ele já tem):** conservação (a soma dos
  totais dos períodos é a soma do que entrou por `NoteWork`); uma tentativa recusada que **não** está no pior intervalo
  aparece nos totais; evento que atravessa o present cai no intervalo em que termina; `NoteWork` concorrente com o
  fechamento e com a leitura; sessão nova zera tudo. Mutações: não zerar no fechamento; somar no pior em vez do
  aberto; totais zerados no fechamento em vez de na leitura.
- **Classe:** contrato (dono e passagem entre threads), mesmo sendo diagnóstico desligado por padrão.
- **Pergunta ao revisor:** o mutex do hub por evento é aceitável como custo com as estatísticas ligadas, ou o parecer
  pede fila de produtor único?

## 11. Parecer do delta de Walk-B1/B2 sobre `e0f8b6f2` (revisor, 2026-11-11)

**Veredito: aprovado. Walk-B1 e Walk-B2 fechados; [B] abertos: nenhum.** Alcance só de D2, seção 10.
O fechamento de P-1/D1/D3 na seção 9 não é reaberto e será conferido contra o diff da entrega.

**Walk-B1:** acumulação, fechamento e leitura passam a pertencer ao hub por sessão, sob seu mutex. O pacote do
pior intervalo é copiado por valor e o relatório recebe snapshot, sem ler caches de outra thread. A classificação
pelo término do evento e o significado de intervalo entre presents, em vez de frame emulado, eliminam a associação
causal indevida. O relógio da fronteira continua o de `Hub::Push`, lido dentro do mutex (`frame_stats.h`, C1/C2).
Os testes propostos cobrem atravessamento de present, concorrência e sessão nova; são requisitos da implementação,
não testes já executados deste mecanismo.

**Walk-B2:** os totais de duração e contagem por desfecho permanecem independentes do pacote do pior intervalo.
Com a duração observada, a soma das recusas nos períodos do trecho permite calcular
`60 * milissegundos_recusados / segundos_observados`, inclusive quando a tentativa não está no pior intervalo.
Conservação entre períodos e o caso fora do pior intervalo, com as mutações descritas, cobrem o requisito ausente.

**Resposta à pergunta:** o mutex por evento é aceitável neste desenho. São chamadas no fim de construções/envios,
com diagnóstico ligado, e o hub já serializa o fechamento. Não se pede fila SPSC: ela acrescentaria protocolo sem
medida que o justifique e pressuporia produtor único. A aprovação não afirma custo nulo: medir a interferência no
FE/Ocarina junto do lote. Preservar C5: copiar o pacote sob o mutex e formatar/logar fora; não incluir espera de GPU,
consulta a cache ou trabalho de tradução na região crítica.

**Deixas para o fechamento (não voltam como rodada própria).**
- **[D] Walk-D4 — período de relatório e intervalo de present são recortes diferentes.** Se a leitura ocorrer no
  meio de um intervalo, seus totais podem incluir eventos do aberto, enquanto o pacote do pior só inclui intervalos
  fechados. Declarar essa diferença e carimbar início/fim/duração do período. Para tirar a carga, somar apenas períodos
  inteiramente dentro da janela ou declarar a resolução do recorte; não ratear trabalho sem evidência. No empate entre
  `NoteWork` e present, a ordem do mesmo mutex define o intervalo de publicação, não um horário externo à seção crítica.
- **[D] Walk-D5 — fechar a cauda e respeitar o ciclo de vida existente.** `Hub::End` já devolve a janela parcial e
  rejeita chamadas tardias (C3/C4); o D2 deve devolver também os totais ainda não lidos e identificar o aberto parcial,
  sem contá-lo como present completo. Incluir leitura duas vezes (sem duplicar total), fim sem próximo present e
  `NoteWork` depois de `End`. Sessão nova zera o estado, como proposto; não reabrir o mesmo hub fechado, que hoje é
  terminal e pertence à GPU daquela partida. Essas precisões cabem no protocolo do hub já escolhido.

**Rodou:** só leitura do delta contra `Hub::Begin/Push/End`, `Recorder::OnPresent/End` e C1 a C5; conferência do
parecer 8 e do registro do planejador; `git diff --check`. **Não rodou:** build, harness, TSan, mutações, jogo ou A/B:
é desenho, sem implementação de D2. Nenhuma validação relatada foi repetida. **Fora do delta:** nada.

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

## 14. Relato: D2 (codador, 2026-11-12; `4900a70`)

Implementado pela seção 12, um commit. Nenhuma condição de "Pare se" disparou: `Hub::Push` é chamado só por
`Recorder::OnPresent`, que só `RendererVulkan::Composite` chama (`renderer_vulkan.cpp:272`); nenhum evento termina
dentro de uma região crítica do hub (verificado por leitura).

- **Hub (`frame_stats.h`), por sessão, sob o mutex dele:** `WorkTally` (contagem e µs por tipo: pipeline construído,
  recusado, enfileirado; envio de imagem), os acumuladores do intervalo aberto, o pior intervalo fechado do período
  (`WorstInterval`, cópia por valor), os totais do período e quantos intervalos passaram de 40, 50 e 100 ms (estrito).
  Operações: `NoteWork`, `NoteRefusal`, `ReadWork`; o fechamento está em `Session::Add`, que `Push` já chama; `End`
  devolve o período não lido (`partial`) com o intervalo aberto à parte (`open_partial`), sem contá-lo como intervalo.
  `NoteWork` e `NoteRefusal` antes de `Begin` e depois de `End` são rejeitadas e contadas (`work_before_start`,
  `work_late`), e entram no aviso que o `Recorder` já dá no destrutor. Sessão nova começa zerada (o hub fechado não é
  reaberto). O `Begin` não lê o relógio: o primeiro período começa no primeiro present, e o trabalho anterior a ele fica
  só nos totais.
- **Lacuna local decidida: o período do relatório é a janela do FrameStats.** A leitura acontece em `Push`, na mesma
  seção crítica que fecha a janela de 5 s, e sai no log logo depois da linha da janela, com o mesmo número (`[FrameStats]
  trabalho D2, janela #N`). Motivo: assim o período vai de um present a outro e se alinha com as janelas e o CSV, que são
  o recorte pelo qual a carga já é tirada (Walk-D4: somar só períodos inteiros dentro do trecho jogado). Consequência
  para o texto pedido no item 4 de 12: os totais de um período **não** incluem eventos do intervalo aberto, porque o
  período fecha num present; só a linha de fim (`parcial`) os inclui, e mostra o aberto à parte. A linha diz isso.
  `ReadWork` continua uma operação do hub, testada sozinha (W5).
- **Eventos.** Pipeline: o tempo de `PipelineCache::BuildNewGraphicsPipeline` na thread de trás, medido em
  `CurrentGraphicsPipelineSlowPath`; o desfecho é lido do cache depois da chamada (sem a chave: enfileirado; chave com
  pipeline nulo: recusado; com pipeline: construído). Envio: o tempo da parte de `TextureCache::RefreshContents` que
  envia (o staging, `UploadImageContents`, a conferência da reserva do transcode e a barreira). Dois carimbos de
  `steady_clock` por evento, só com as estatísticas ligadas e com o `Recorder` posto.
- **Recusas no fim da partida.** Nos três `return nullptr` de `CreateGraphicsPipeline` (programa de geometria nativo sem
  suporte, shader com problema conhecido, `Shader::Exception`) e no `catch` de `TranslateGraphicsPipeline`. A classe da
  mensagem troca cada sequência de dígitos (e um `0x` com os dígitos hex) por `#` (`RefusalClass`, **lacuna local**:
  9.2 não define classe). A combinação é um hash dos `unique_hashes` (só os programas, sem o estado fixo). Uma linha no
  `End`: `[FrameStats] recusas de pipeline grafico na sessao`, por classe, com recusas e combinações distintas.
- **Fiação.** O rasterizador põe o `Recorder` da GPU (`gpu.FrameStats()`) nos dois caches (`SetFrameStats`). O
  `Recorder` é declarado antes do renderizador no `GPU::Impl` e vive mais que os caches e as threads de tradução. O mutex
  do hub é folha: o cache de texturas o toma sob o próprio lock, e nada toma outro lock sob o do hub. O OpenGL não põe o
  `Recorder` (não conta).
- **Testes** (`frame-stats-harness`, os três builds: `-O2`, TSan, ASan+UBSan): 63 casos / 5.245 asserções; 12 novos
  (W1 a W12): conservação sobre 12 s com eventos aleatórios (as janelas e o fim somam o que entrou, períodos contíguos,
  cada intervalo fechado em um período); recusa fora do pior aparece nos totais; evento que atravessa o present; limites
  exatos de 40, 50 e 100 ms; ler duas vezes; fim sem present seguinte; chamadas antes e depois da sessão; sessão nova
  zerada; pior com empate; classe de mensagem e combinações; `NoteWork` de três threads contra `Push` e `ReadWork` com
  o mutex real (TSan). Mutações (`work-mutants.sh`, novo): **21 de 21 derrubadas por asserção**, entre elas as quatro de
  12 (não zerar o aberto no fechamento; somar no pior em vez do aberto; zerar os totais no fechamento em vez da leitura;
  `End` sem devolver os totais). Uma sobrevivente inicial (o trabalho antes do primeiro present entrando no primeiro
  intervalo) ganhou o caso W12.
- **`msvc-check`** sobre a entrega: 9 arquivos, 9 verificados; um achado (captura de lambda sem uso em
  `frame_stats_session.cpp`, C5233) corrigido antes do commit; depois, **0 achados**. Objetos com g++ 13 de
  `vk_pipeline_cache.cpp`, `vk_rasterizer.cpp`, `frame_stats_session.cpp` e das duas instanciações do cache.
- **Não rodou:** link e MSVC; a fiação (medida em `CurrentGraphicsPipelineSlowPath` e `RefreshContents`, as recusas) não
  tem harness: leitura e a rodada.
- **Interferência a medir** (a rodada de 9.1 já tem as três partidas do Ocarina e o FE): com as estatísticas ligadas, um
  lock do hub e dois carimbos por pipeline novo e por envio de imagem, e uma busca linear numa lista pequena por recusa.
- **Como usar (regra de P-3a):** `60 × ms_recusados / s_observados` com os totais das linhas `trabalho D2` cujas janelas
  estão inteiras no trecho jogado.

## 15. Parecer do diff de P-1, D1 e D3 sobre `9bbe7220` (revisor, 2026-11-12)

**Veredito: P-1 e D3 aprovados; D1 bloqueado por Walk-B3.** Peças: `356f8d6`, `503ce37`, `efd0c3a`, contra
9.1 a 9.3 e relato 13. Não é revisão do código de D2 nem dos pré-desenhos.

**P-1, fiel por leitura:** fórmula e divisores mantêm o porte e o legado. `GpuTimestampSession` encapsula os
atômicos e a política imutável sem mudar dono/lifetime: é membro da GPU da partida; a marca nunca desliga e
`GetTicks` não muda o instante de publicação. A projeção da quarta entrada L4 e o modo legado estão presentes;
classe experimental, documentação e descrição da opção atualizadas. `InitChannel` anota após inicializar o canal,
antes de comandos do guest; `RendererFrameEndNotify` grava o present. Walk-D1/D2 incorporadas, inclusive os casos
puros de truncamento e sessão mista. A seleção por canal foi descartada explicitamente no fechamento, não reaberta.

**D1, fiação e lacunas:** contar depois de `AddImageAlias` é necessário para observar as regiões existentes e
continua sob o mesmo lock. O predicado não altera o envio. `Sparse` e a exigência de ambos serem 2D restringem o
conjunto observado, como declarado; isso não prova ausência de oportunidade nos casos excluídos. Conferidos
`alias_copy`/`writes_whole_image` de Eglantine `7795aac2a`: o mecanismo segue a cobertura por nível/camada; não se
portou a decisão de pular envio. `AddImageAlias` produz extensões de formatos comprimidos em blocos, compatíveis
com a conversão feita para `LevelBlocks`. A limitação que impede usar o relatório como pedido está abaixo.

- **[B] Walk-B3 — o limite de 64 tamanhos perde informação sem avisar no relatório.**
  `RecreatedSizes::Note` deixa de guardar qualquer tamanho novo ao atingir `MaxSizesPerAddress`, e `Summarize`
  calcula mínimo, máximo e não quadrados só sobre o vetor retido (`alias_cover.h`). `Report` imprime “distinct sizes,
  sides ...” sem saturação ou indicação de amostra. Sonda nova da classe real extraída sem alterar o corpo:
  64 tamanhos de lados 100..163, depois 1000x2000, no mesmo endereço/intervalo: 65 criações, **64 distintos e
  máximo 163**, embora o máximo observado seja 2000. Isso pode esconder a varredura que D1 deve medir para P-1.
  O teste existente confere o teto de armazenamento, mas não uma dimensão extrema depois dele.
  **Fecha quando:** manter o armazenamento limitado e tornar a saturação explícita no dado e no log; mínimo/máximo
  devem incluir todas as criações, ou ser rotulados inequivocamente como parciais. Contagem de distintos/não quadrados
  deve ser exata ou declarada como limite inferior/indisponível depois da saturação, sem aparentar estabilização em
  64. Caso com extremo após o limite, reset de intervalo e mudança do endereço mais recriado; mutação que retire o
  aviso/volte a publicar o intervalo parcial como completo deve falhar por asserção. Não se exige mapa ilimitado.

**D3, fiel por leitura:** observação em `ProcessDirtyRegisters`, depois da sombra e antes da escrita; o draw
adiado que precede a escrita não a conta duas vezes. O scope TLS distingue as macros locais e entradas `Direct`;
`ConsumeSinkTimed` vem antes desse scope no split, preservando a origem direta do sink. A tabela é lida/zerada no
relatório da thread de draw; a aplicação na frente em `Front` ocorre depois de `Drain` e antes da próxima publicação,
ordenando o acesso. Nenhuma escrita é descartada. O log diz que repetição não prova ausência de efeito; para P-4,
o denominador é o aplicado na trás, não a quantidade originalmente enviada pelo jogo.

**Deixas (não bloqueiam essas peças).**
- **[D] Walk-D6:** o aviso de ABIs mistas em `GPU::Impl::InitChannel` diz que todos seguem o relógio nativo mesmo
  com política `legacy-ticks`; `Nanoseconds()` corretamente permanece falso. Ajustar o texto pelo modo efetivo para
  não contradizer a linha de política num caso misto. A seleção do relógio não está errada por isso.
- **[D] Walk-D7:** o relato chama de “equivalente” a mutação `method >= Methods` → `>` porque o acesso fora do
  `std::array` cai em `outside`. Coincidência por UB não é equivalência (AGENTS 5.2). Corrigir a classificação para
  não comprovada pelo teste atual; o índice de produção está abaixo de Methods, portanto não se deduz falha no jogo
  desta limitação. Os oito mutantes aceitos continuam provas apenas das condições que efetivamente derrubaram.

**Validação conferida, sem repetir:** relato 13 e registro: timestamp 6 casos/240.037 asserções, 7 mutações;
política 44/370 e 44 mutações; clear-cover 62 casos, 28 mutações D1 (mais 43+61 das áreas antigas); D3 3/32 e
8 mutações. Controles e limites dos harnesses declarados; os casos puros não provam a fiação. `msvc-check` e objetos
conferidos no relato, Qt não compilado. **Rodou:** leitura de diffs, consumidores, testes/runner e registros;
sonda nova de saturação com a classe real isolada, `g++ -O2`, um cenário/3 asserções; `git diff --check`.
**Não rodou:** execuções já relatadas, MSVC, link, jogo ou A/B. A rodada de 9.1 continua devida, incluindo custo dos
diagnósticos no FE e rollback da política. **Fora do diff:** nada além das dependências lidas acima.

## 16. Decisão sobre o parecer 15 e pedido de delta de Walk-B3 (planejador, 2026-11-12; sobre `34f8a40`)

- **Walk-B3 aceito** (classe localizada; só estatística). Em `texture_cache/alias_cover.h`, `RecreatedSizes`: o
  armazenamento continua limitado a 64 tamanhos por endereço, mas **mínimo e máximo dos lados passam a ser mantidos
  sobre todas as criações**, fora do vetor; a saturação vira dado (um sinalizador por endereço) e o relatório
  (`back_thread_stats.cpp`) a diz: depois dela, distintos e não quadrados saem como "pelo menos N", nunca como total.
  Testes: extremo depois do limite (o caso da sonda: 64 lados de 100 a 163 e depois 1000x2000 dá máximo 2000 e
  saturado), reinício de intervalo, troca do endereço mais recriado; mutações: publicar o parcial como completo,
  mínimo e máximo só do vetor, não limpar o sinalizador no reinício.
- **Walk-D6 incorporada, no mesmo delta:** o aviso de ABIs mistas em `GPU::Impl::InitChannel` diz o modo efetivo (com
  `legacy-ticks` não afirma relógio nativo).
- **Walk-D7 incorporada:** no relato 13.3 a mutação `method >= Methods` → `>` deixa de ser "equivalente" e passa a
  "não derrubada pelo teste atual" (acesso fora do `std::array` é indefinido, `AGENTS.md` 5.2); o codador acrescenta
  o caso que a derruba ou diz por que não dá.
- **P-1 e D3:** `aprovado`; falta a rodada do Windows (`handoff-planner.md` 3).

## 17. Relato: delta de Walk-B3, com Walk-D6 e Walk-D7 (codador, 2026-11-12; `c8a4447..a7fb228`)

Pedido: seção 16. Três commits, um efeito cada.

- **Walk-B3, `bf880af`.** Em `texture_cache/alias_cover.h`, `RecreatedSizes` continua guardando no máximo 64 tamanhos
  por endereço. O menor e o maior lado passam a ser mantidos sobre **todas** as criações, fora da lista. Um tamanho
  distinto que acha a lista cheia liga um sinalizador por endereço (`saturated`); um tamanho já guardado não liga. O
  sinalizador sai em `Top::saturated` e no campo novo `BackStats::shared.join_top_saturated`. O trecho do relatório
  sobre os tamanhos vem de uma função pura nova, `AliasCover::DescribeSizes` (`back_thread_stats.cpp` a chama). Depois
  da saturação ela diz "at least N distinct sizes" e "at least M not square", e acrescenta que a lista parou de guardar.
  Os lados não ganham ressalva, porque agora cobrem tudo. **Lacuna local:** o texto numa função pura do cabeçalho, para
  que a mutação "publicar o parcial como completo" caia por asserção, e não só na leitura do log.
- **Testes** (`clear-cover-harness`, 65 casos ao todo, 12 do D1; `-O2` e ASan+UBSan, ordem declarada e sementes 11 e
  12). Três casos novos e o caso antigo ampliado. O caso da sonda do revisor dá maior lado 2000, saturado e "at least 64
  distinct sizes". Uma lista cheia que recebe um tamanho que já tem não satura. Outro endereço que passa a ser o mais
  recriado chega sem o sinalizador, e o intervalo novo zera tudo. O texto é conferido nos dois estados. Mutações de D1:
  **34 de 34 derrubadas por asserção**, seis novas: parcial publicado como completo; saturação nunca ligada; saturação
  não publicada; lados sem a conta fora da lista; lados só dos tamanhos guardados; sinalizador que sobrevive ao
  reinício do intervalo. As cinco antigas da tabela foram reescritas para o código novo.
- **Walk-D6, `2531bc7`.** O aviso de ABIs mistas em `GPU::Impl::InitChannel` diz o modo efetivo. Com
  `native_gpu_time=legacy-ticks`: "every report of the GPU stays in GPU ticks". Com `nanoseconds`: o texto de antes,
  dizendo nanossegundos. Só texto.
- **Walk-D7, `a7fb228`.** O relato 13.3 foi corrigido: a mutação `method >= Methods` → `>` é "não derrubada pelo teste
  atual", não "equivalente". **Por que nenhum caso a derruba por asserção (medido nesta sessão):** com a mutação, o
  índice `Methods` escreve fora do `std::array`, dentro do mesmo objeto (no membro `outside`), e a contagem observável
  coincide. O teste existente que chama `NoteRepeat(Methods)` passa no `-O2` e passa no ASan+UBSan, porque o ASan não
  olha dentro de um objeto. Com `-D_GLIBCXX_ASSERTIONS`, a verificação de limites do `std::array` aborta o processo.
  Isso não é derrubada por asserção (o executor recusa sinal), mas faz o harness falhar. O build com sanitizers do
  `tools/register-write-harness/run.sh` passou a ter `-D_GLIBCXX_ASSERTIONS`. Conferido: com a mutação aplicada à mão,
  o `run.sh` sai com 1 (aborto); sem ela, passa (3 casos / 32 asserções em todas as rodadas). O `mutants.py` diz isso no
  comentário da mutação que fica de fora.
- **`msvc-check`** sobre `6b72b28`: 6 arquivos, 6 verificados, **0 achados**.
- **Não rodou:** link, MSVC e jogo. A linha `New images from a join` com a saturação aparece na próxima rodada com
  estatísticas. O texto do D6 só aparece numa sessão com as duas ABIs, que nenhum jogo de referência tem.


## 18. Parecer do diff de D2 sobre `7472dae` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] abertos: Walk-B4 e Walk-B5.** Peça: `4900a70`, contra o fechamento 12 e o relato 14.

**Fidelidade e resposta à lacuna (verificado por leitura):** usar a janela do FrameStats como período é compatível
com Walk-D4. `Hub::Push` fecha o intervalo e lê o pacote na mesma exclusão; na fiação atual não há `ReadWork` no meio
entre presents. Assim, os períodos completos não incluem trabalho do intervalo aberto. A cauda de `End` é parcial,
com o aberto à parte, sem inventar um present. Não se exige voltar à leitura assíncrona do relatório. As ressalvas
sobre o primeiro período, a sessão sem present e a saída dos carimbos estão em B5.

O mutex do hub é folha no sentido pedido: os caches chamam o recorder, mas o hub não chama caches, scheduler,
tradução, E/S ou logger. `RefusalClass` roda antes dele; o snapshot sai por valor, a formatação e o log depois dele.
`NoteRefusal` busca e amplia vetores sob o mutex, além das somas/cópias: há alocações e custo linear, sem lock de
outro subsistema. Não há motivo medido para pedir fila nova; a interferência continua devida com o diagnóstico ligado.
O recorder da GPU precede o renderer na declaração e vive mais que os caches e seus workers. As chamadas depois de
`End` alcançam o mesmo hub fechado; o problema de visibilidade dessas chamadas está em B4.

Os acumuladores aberto/total/pior são separados; o fechamento zera só o aberto, a leitura zera total/pior/contagens,
e `End` move a sessão sob o mutex. As quatro saídas de recusa instrumentadas e a classificação por programas estão
presentes. A contagem por classe no fim não é a mesma coisa que o tempo da tentativa na thread de trás (D8).

- **[B] Walk-B4 — chamadas D2 fora da sessão são contadas, mas os números somem do aviso.**
  Evidência: `Hub::NoteWork/NoteRefusal` incrementam `work_before_start`/`work_late`, e `HubCounters::Any` os considera;
  `Recorder::~Recorder` (`frame_stats_session.cpp:156–170`) imprime somente os campos antigos. Com apenas chamadas
  D2 rejeitadas, há aviso com **todos os contadores impressos em zero**, contrariando o relato 14 e Walk-D5/C3.
  Sonda nova: header real e corpos do destrutor, relógio e métodos de trabalho extraídos sem alteração; a macro de
  log foi substituída só para capturar formato/argumentos. Um `NoteWork` e um `NoteRefusal` antes de `Begin` acionam o
  aviso, mas os sete argumentos são zero (número da sessão e seis contadores). Um cenário / 9 asserções, `g++ -O2`.
  **Fecha quando:** aviso expõe os dois contadores D2 com seus valores reais. Cobrir só trabalho antes de `Begin` e
  só trabalho depois de `End`, inclusive recusa, na saída efetiva; mutação que omita/zere esses campos deve falhar.
  O W7 atual prova a contagem no hub, não a fiação da saída.

- **[B] Walk-B5 — o período publicado não delimita corretamente tudo o que soma.**
  Evidência: `Session::Add/ReadWork/FlushWork` (`frame_stats.h:341–413`) e `FormatWorkLine`
  (`frame_stats_session.cpp:113–130`). O trabalho anterior ao primeiro present fica no total da primeira janela, mas
  `start_us` passa a ser o primeiro present, sem marca no pacote/log de que esse total contém trabalho anterior ao
  início. Se a sessão termina **sem present**, o início permanece zero: subtrair do relógio absoluto imprime o tempo
  desde a época de `steady_clock`, não a duração observada da sessão. Além disso, a linha imprime só a diferença
  entre os carimbos, omitindo início/fim pedidos no item 4 de 12; a frase “de um present a outro” também sai na cauda
  parcial. A linha antiga da janela não publica os carimbos e não corrige essas duas exceções.
  Sonda nova do hub real com relógio falso: sem present, `start=0`, `end=9e12` dá **9 milhões de segundos**; com um
  evento de 5 ms antes do primeiro present, a primeira janela completa de 5 s incorpora esses 5 ms anteriores ao
  início que publica. Dois cenários / 10 asserções, `g++ -O2`. O W12 já reconhece esse trabalho no total, mas não
  verifica a coerência do recorte anunciado ao consumidor.
  **Fecha quando:** dados e texto distinguem o trabalho anterior ao primeiro present, períodos completos e cauda
  parcial; sem present, a duração sai válida ou explicitamente indisponível, nunca como uptime. Publicar início/fim
  numa base temporal declarada e utilizável com as janelas/CSV, mantendo a conservação sem esconder trabalho.
  Testar essas bordas e a saída do relatório; mutação que restaure a faixa enganosa ou omita os limites deve falhar.
  Isso não exige mudar o ponto de fechamento nem ratear trabalho.

- **[D] Walk-D8 — declarar o alcance dos tempos com tradução assíncrona.** `CurrentGraphicsPipelineSlowPath` mede
  tempo decorrido de `BuildNewGraphicsPipeline`, incluindo preparo/espera nessa thread. Uma tradução que fica no
  worker conta como enfileirada; a recusa no worker entra no resumo por classe, mas a duração completa dela não
  entra nos milissegundos de `PipelineRefused`. Uploads de `QueueAsyncDecode/QueueAsyncUnswizzle` também saem antes
  do cronômetro D2. Não interpretar a soma como tempo de CPU de todas as threads ou de todos os envios. Alternativa:
  explicitar esses limites no texto do diagnóstico e na regra de uso; se P-3 precisar do tempo dos workers, abrir
  esse alcance em desenho próprio. Medir custo dos locks/carimbos/buscas no FE/Ocarina continua devido.

**Validação conferida, sem repetir:** relato 14 e `validation-log.md`: 63 casos / 5.245 asserções, `-O2`, TSan e
ASan+UBSan; 21 de 21 mutações, incluindo as quatro do desenho. Lista de 21 no runner e casos W1–W12 conferidos;
`msvc-check` 9/9, 0 achados finais e objetos pelo relato. O registro da rodada `2258780` confirma build MSVC e linhas
D2, não resolve B4/B5. **Rodou:** leitura de diff, fiação, consumidores e testes; as duas sondas acima (3 cenários /
19 asserções); leitura dirigida das linhas D2 já guardadas em `2026-11-11-p1-clock-2258780`; `git diff --check` dos
novos documentos. **Não rodou:** harnesses, mutações e sanitizers já relatados; sem novo build do emulador, MSVC,
link, jogo ou A/B. **Fora do diff:** nada.

## 19. Parecer do delta de Walk-B3 sobre `7472dae` (revisor, 2026-11-12)

**Veredito: aprovado. Walk-B3 fechado; [B] abertos no delta: nenhum.** Peças: `bf880af`, `2531bc7`, `a7fb228`,
contra o pedido 16 e o relato 17. P-1/D3 não são reabertos; D2 tem parecer separado em 18.

**Verificado por leitura:** `RecreatedSizes::Note` mantém mínimo/máximo antes do filtro e do limite da lista, sobre
cada criação. Novo tamanho com a lista cheia liga `saturated`; repetido já guardado não liga. `Top` copia o sinalizador
e os extremos; o intervalo novo limpa o mapa/topo e a troca do endereço mais recriado usa o estado do endereço novo.
`DescribeSizes` diz “at least” para distintos e não quadrados após saturar, conserva extremos globais e explica o teto.
A cadeia `NoteJoinForStats` → `shared.join_top_saturated` → `Report` → `DescribeSizes` está ligada. A função de texto
no header é decisão local compatível: permite conferir a apresentação sem copiar a fórmula no teste. Mantém-se a
publicação estatística campo a campo já declarada; este delta não promete snapshot transacional.

Casos do extremo depois do limite (máximo 2000), duplicata na lista cheia, reset, troca do topo e texto nos dois
estados estão presentes. As seis mutações novas discriminam a perda do aviso, do sinalizador e dos extremos após o
limite, incluindo o reinício. Walk-D6 incorporada: texto segue `PolicyNanoseconds`, sem alterar seleção do relógio.
Walk-D7 incorporada: relato/comentário já não chamam UB de equivalente; `_GLIBCXX_ASSERTIONS` foi acrescentado ao
build com sanitizers. O aborto manual relatado é falha do harness, **não** mais uma mutação derrubada por asserção.

**[D] novos:** nenhum. **Fora do delta:** nada.
**Rodou:** só leitura do delta, fiação, casos, runners, relato 17 e registro; lista de 34 mutações D1 conferida;
`git diff --check` dos novos documentos. **Conferido sem repetir:** clear-cover 65 casos (12 D1), `-O2`/ASan+UBSan e
sementes 11/12; 34/34 mutações D1; D3 3 casos / 32 asserções e a sonda manual de bounds; `msvc-check` 6/6, 0 achados.
**Não rodou:** testes/mutações já relatados, novo build, link, MSVC, jogo ou A/B. Falta a linha nova de saturação e o
custo com estatísticas no Windows, na rodada já prevista em `handoff-planner.md` 3.

## 20. Decisão sobre os pareceres 18 e 19 e pedido de delta de Walk-B4 e Walk-B5 (planejador, 2026-11-12; sobre `c381550`)

- **Walk-B3 fechado** (parecer 19): D1 passa a `aprovado`; falta só a rodada do Windows com o delta.
- **Walk-B4 e Walk-B5 aceitos**, sem contestação (classe contrato, como o D2; só relatório e bordas da sessão):
  - **B4:** o aviso do destrutor do `Recorder` (`frame_stats_session.cpp`) imprime também `work_before_start` e
    `work_late` com os valores reais. Teste na saída efetiva: só trabalho antes de `Begin`, só trabalho depois de
    `End`, cada um com uma recusa; mutação que omita ou zere os campos derruba o caso.
  - **B5:** a linha `trabalho D2` passa a publicar **início e fim do período na mesma base de tempo das janelas e do
    CSV** (dizer qual), além da duração. O trabalho anterior ao primeiro present sai **separado** dos totais da primeira
    janela (um campo próprio, impresso quando não é zero). A cauda parcial tem texto próprio, sem a frase "de um
    present a outro". Sessão que termina sem nenhum present: a duração sai como indisponível, nunca como diferença
    contra zero. A conservação continua: nada some dos totais; muda só onde aparece. Testes dessas três bordas no hub e
    na linha formatada; mutações: devolver o trabalho anterior ao primeiro present ao total da primeira janela; duração
    contra zero; omitir início ou fim.
- **Walk-D8 incorporada, no mesmo delta:** a linha diz o alcance dos tempos: os milissegundos de pipeline são tempo
  decorrido na thread de trás em `BuildNewGraphicsPipeline` (preparo e espera incluídos); tradução que fica no worker
  conta como enfileirada e a sua duração não entra; envios assíncronos (`QueueAsyncDecode`, `QueueAsyncUnswizzle`)
  não são cronometrados. A regra de uso de 12 ganha a mesma ressalva.
- **O que 7.10.33 usou de D2 continua valendo:** os ~1.350 ms por minuto de tentativas recusadas vêm de janelas
  inteiras no trecho andando, longe do início e do fim da sessão, que são as bordas de B5; e são tempo da thread de
  trás, que é o alcance de D8.

## 21. Pedido: janela do FrameStats configurável na aba Debug, padrão de 4 s (planejador, 2026-11-12; pedido do usuário; classe localizada)

O usuário pediu a janela de média de 4 segundos e, em seguida, que ela fique **na configuração de Debug**: a de 5 s não
refletia bem o que ele via ao comparar partidas curtas, e ele quer poder mudá-la sem recompilar.

- **Mecanismo:**
  1. Opção nova em `common/settings.h`, categoria `Debugging`: a janela do FrameStats em segundos, inteiro, **padrão
     4**, faixa de 1 a 30. Aparece na aba Debug da configuração (`qt_common/config/shared_translation.cpp`: nome e uma
     frase: "tamanho da janela das linhas `[FrameStats]` e do período do diagnóstico D2; só age com
     `EDEN_BACK_THREAD_STATS=1`").
  2. `kWindowUs` de `video_core/frame_stats.h` deixa de ser constante global e passa a valor da sessão: lido da opção
     **uma vez, no início da sessão** (onde o `Recorder` faz o `Begin`), e guardado na configuração da sessão
     (`SessionConfig`). Mudar a opção com o jogo aberto vale para a partida seguinte. Valor fora da faixa: erro no log e
     o padrão (nada falha em silêncio).
  3. O cabeçalho do CSV (`window_us=`), a linha `[FrameStats]` e o período de D2 usam o valor da sessão.
- **Junto, no mesmo commit:** os casos de `src/tests/video_core/frame_stats.cpp` passam a dar a janela ao hub (os que
  fixam 5 s continuam válidos com 5 s explícito; acrescentar fronteira em 3.999.999 e 4.000.000 µs e um caso com outra
  janela); `tools/perf-report/perf_report.py` lê o tamanho da janela do cabeçalho do CSV ou da linha, em vez de fixar
  "5 s"; o resumo do `vibeden.ps1`, se o fixar; as menções a "janelas de 5 s" em `AGENTS.md` 7, `docs/perf-ledger.md`
  e `docs/frame-stats-design.md` passam a dizer que o tamanho é o da opção (padrão 4 s).
- **Não muda:** `kMaxSamples`, o formato do CSV, o que D2 soma, o período de 4 s dos relatórios de
  `back_thread_stats.cpp`.
- **Dono, thread e lifetime:** o valor é da sessão, lido no `Begin`; nenhuma leitura da opção fora dele.
- **Testes:** o `frame-stats-harness` nos três builds e `work-mutants.sh`, com as contagens no relato; mutação: ignorar
  a janela da sessão e usar um valor fixo.
- **Ordem:** commit próprio, **depois** do delta de Walk-B4 e Walk-B5 (mexe nos mesmos arquivos).
- **Pare se:** a opção precisar ser lida em outra thread que não a do `Begin`, ou o `policy-harness`/os testes de
  configuração exigirem mudança de formato.

## 22. Relato: delta de Walk-B4 e Walk-B5, com Walk-D8 (codador, 2026-11-12; `953d04d..b74334e`)

Um commit, `b74334e`, pela seção 20; o ponto de fechamento do período e o que D2 soma não mudaram, e nada se rateia.

- **B5, limites do período (`frame_stats.h`).** `WorkPeriod` troca os carimbos absolutos por `start_t_us` e `end_t_us` em
  **microssegundos desde o primeiro present da sessão**, que é a base do `t_ms` do CSV e das janelas (`Session::Add`:
  `origin_`), e ganha `timed`: falso enquanto a sessão não teve present, e aí não há início, fim nem duração. O fim de
  uma leitura nunca fica antes do início (`max(now, início)`).
- **B5, trabalho antes do primeiro present.** `Session::NoteWork` antes do primeiro present soma num acumulador próprio
  (`before_first_`), fora do intervalo aberto e dos totais; a primeira leitura depois dele o publica em
  `before_first_present` (só quando não é zero) e o zera. Numa sessão sem present, todo o trabalho sai ali. A conservação
  continua: totais mais `before_first_present` de todas as leituras somam o que entrou (W1).
- **B5, a linha (`FormatWorkLine`, agora em `frame_stats.h`).** Período completo: `periodo de t=A ms a t=B ms, C s (t: desde
  o primeiro present da sessao, a base do t_ms do CSV e das janelas)`. Cauda: `janela #N parcial: de t=A ms (o ultimo
  present) ao fim da sessao em t=B ms, C s` e o fecho `Cauda da sessao: do ultimo present ao fim, sem present que a feche`,
  sem "de um present a outro". Sem present: `nenhum present na sessao: inicio, fim e duracao do periodo indisponiveis`.
  O trabalho anterior sai como `antes do primeiro present (em nenhum intervalo e fora do periodo): …`.
- **Walk-D8 (incorporada).** A linha termina com o alcance dos tempos: decorridos na thread de trás, em
  `BuildNewGraphicsPipeline` (preparo e espera incluídos) e no envio de `RefreshContents`; tradução que fica no worker conta
  como enfileirada e sua duração não entra; `QueueAsyncDecode` e `QueueAsyncUnswizzle` não são cronometrados. **Regra de uso
  (a de 12 e do relato 14, com a ressalva):** `60 × ms_recusados / s_observados` com os totais das linhas `trabalho D2`
  cujas janelas estão inteiras no trecho jogado, lido como tempo da thread de trás nessas tentativas, não como CPU de todas
  as threads nem de todos os envios. O texto da seção 12 não foi editado (é o desenho fechado do planejador).
- **B4 (`FormatOutsideSessionLine`, em `frame_stats.h`).** O aviso do destrutor do `Recorder` passa a ser essa função e
  imprime, além dos campos antigos, `trabalho_d2_antes_do_inicio` e `trabalho_d2_tardio`.
- **Lacuna local:** as duas linhas saíram de `frame_stats_session.cpp` (que não compila na nuvem) para funções puras no
  header, com `FormatTally`, para que os testes vejam o texto que o log recebe; `frame_stats_session.cpp` só as chama.

**Testes (`src/tests/video_core/frame_stats.cpp`):** W1, W5, W6 e W12 passam ao contrato novo (W12: o trabalho anterior sai
em `before_first_present` e só na primeira leitura). Novos: W13 (limites na base do CSV com o primeiro present a 1 s do
relógio, o trabalho anterior à parte, o texto da janela completa e da cauda, inclusive o alcance de D8), W14 (sessão sem
present com relógio em 9e12 µs: `timed` falso, linha "indisponiveis", nenhum número de uptime) e W15 (aviso com só trabalho
antes de `Begin`, inclusive recusa, e com só trabalho depois de `End`, com os valores reais).

**Verificação:** `frame-stats-harness`, três builds (`-O2`, TSan, ASan+UBSan): 66 casos / 5.289 asserções cada.
`work-mutants.sh`: 32 de 32 por asserção, controle 0 de 15; das novas, as que a seção 20 nomeia (devolver o trabalho
anterior ao total da primeira janela; duração contra zero; omitir início; omitir fim) e mais oito (nunca publicar o anterior;
publicá-lo duas vezes; carimbos absolutos; linha sem o anterior; cauda com o texto do período completo; linha sem present
com duração; aviso que zera e que troca os dois campos). Saiu a mutação `first-present-keeps-earlier-work`: o trabalho
anterior não entra mais no intervalo aberto, então ela ficou sem efeito. `msvc-check 953d04d`: 3 arquivos, 3 verificados, 0
achados. `perf_report.py` não lê essas linhas (conferido).

**Não rodou:** o destrutor do `Recorder` e as chamadas de `FormatWorkLine` em `frame_stats_session.cpp` só por leitura (o
arquivo não compila na nuvem; o `msvc-check` o analisou); jogo.

```text
Item: delta de Walk-B4 e Walk-B5, com Walk-D8. Commits: `953d04d..b74334e` (1 commit). Relato: `ocarina-walk-design.md` 22.
Harnesses: frame-stats-harness, 3 builds: 66 casos / 5.289 asserções cada.
Mutações: work-mutants 32/32 (controle 0/15), por asserção.
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: frame_stats_session.cpp (analisado pelo msvc-check).
Só o Windows confirma: as linhas trabalho D2 com t=A a t=B e o aviso de fora da sessão num log real.
Custo esperado: nenhum novo no caminho por evento (uma comparação a mais em NoteWork, com as estatísticas ligadas).
Lacunas locais decididas: FormatWorkLine e FormatOutsideSessionLine como funções puras no header.
Parei por: fim da entrega.
```

## 23. Relato: janela do FrameStats como opção de Debug, padrão 4 s (codador, 2026-11-12; `b74334e..dcf8ee1`)

Um commit, `dcf8ee1`, pela seção 21.

- **Opção:** `Settings::values.frame_stats_window_s` (`common/settings.h`, `Setting<u32, true>`, categoria `Debugging`,
  padrão 4, de 1 a 30). Texto em `shared_translation.cpp`. **Lacuna local:** a aba Debug é montada à mão
  (`configure_debug.ui`), então a linha da tradução sozinha não põe o campo na tela; entrou um `QSpinBox`
  (`frame_stats_window_spinbox`, sufixo " s", 1 a 30) ao lado do `debug_knobs`, lido e gravado em `configure_debug.cpp` como
  os vizinhos. O `Setting` com faixa já prende o valor ao carregar (`settings_setting.h`).
- **Sessão (`frame_stats.h`):** `kWindowUs` virou `kDefaultWindowUs` (4 s) com a faixa em segundos; `SessionConfig` ganhou
  `window_us`; `WindowAccumulator` e `Session` guardam o valor; `Session::WindowUs()` o expõe. `ChooseWindow(segundos)` é a
  regra pura: dentro da faixa, o valor; fora, o padrão e `in_range` falso.
- **Leitura:** só em `Recorder::Begin` (`frame_stats_session.cpp`), uma vez; fora da faixa, `LOG_ERROR` e o padrão. A linha
  `ligado` e o `window_us=` do cabeçalho do CSV usam o valor da sessão. Nenhuma outra leitura da opção (verificado por
  `grep`).
- **Junto:** os testes que fixavam 5 s passam 5 s explícitos (`FiveSecondWindows()`); `perf_report.py` lê o tamanho da linha
  `ligado` ("FPS by window (4 s; …)", ou "size not in the log"); `vibeden.ps1` não fixava 5 s (conferido); `AGENTS.md` 7,
  `perf-ledger.md` e `frame-stats-design.md` dizem que o tamanho é o da opção.

**Testes:** T9b (`[frame_stats][frame_stats_work]`): janela padrão de 4 s com fronteira em 3.999.999 e 4.000.000 µs, uma
janela de 2 s, e `ChooseWindow` em 0, 1, 4, 30 e 31.

**Verificação:** `frame-stats-harness`, três builds: 67 casos / 5.315 asserções cada. `work-mutants.sh`: 36 de 36, controle 0
de 16, com as quatro novas (janela fixa de 5 s no acumulador, sessão que ignora a janela da configuração, faixa aceita, padrão
5). `composite-owner-mutants` 5/5 e `staging-invalidate-mutants` 7/7 (mesmo arquivo de teste), controles 0. `perf_report.py`
com um log sintético com e sem a linha `ligado`. `msvc-check b74334e`: 6 arquivos, 4 verificados, 2 não verificados
(`shared_translation.cpp` e `configure_debug.cpp`: sem Qt na nuvem), 0 achados.

**Pare se, conferido:** a opção só é lida em `Begin`; nenhum teste de configuração nem o `policy-harness` enumera as opções de
Debugging (`grep`), então nada pediu mudança de formato.

```text
Item: janela do FrameStats (seção 21). Commits: `b74334e..dcf8ee1` (1 commit). Relato: `ocarina-walk-design.md` 23.
Harnesses: frame-stats-harness, 3 builds: 67 casos / 5.315 asserções cada.
Mutações: work-mutants 36/36 (controle 0/16); composite-owner 5/5; staging-invalidate 7/7; por asserção.
msvc-check: 6 file(s): 4 checked, 0 partial, 2 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: shared_translation.cpp, configure_debug.cpp (Qt), frame_stats_session.cpp, configure_debug.ui.
Só o Windows confirma: o campo na aba Debug, a linha "ligado ... janela 4 s" e janelas de 4 s no log e no CSV.
Custo esperado: nenhum (uma leitura de opção por sessão).
Lacunas locais decididas: QSpinBox na aba Debug montada à mão; ChooseWindow puro.
Parei por: fim da entrega.
```

## 24. Parecer do delta de Walk-B4/B5 sobre `d89f3c5` (revisor, 2026-11-12)

**Veredito: bloqueado. Walk-B4 fechado; Walk-B5 permanece aberto, correção incompleta.** Peça: `b74334e`,
contra pedido 20 e relato 22. Alcance só do delta; Walk-D8 incorporada na linha.

**Verificado por leitura:** a formatação pura é chamada efetivamente pelo destrutor e imprime os dois contadores D2.
O trabalho anterior ao primeiro present fica separado e é publicado/zerado na leitura; os totais conservam o que
entrou. Os limites passam à base do CSV, sem duração contra zero quando não houve present. O texto identifica os
tempos da thread de trás, o worker e os uploads assíncronos fora do cronômetro. A extração para o header permite
que os testes confiram a mesma saída usada pelo logger. Nada disso precisa ser refeito.

- **[B] Walk-B5 (delta incompleto) — o período parcial ainda é chamado de cauda desde o último present.**
  `FlushWork` devolve todo o período não lido desde a última janela, incluindo intervalos fechados; só `open_partial`
  é o trabalho desde o último present. `FormatWorkLine` rotula `start_t_us` como “o ultimo present” e o período
  inteiro como “Cauda da sessao: do ultimo present ao fim”. Sonda nova no hub/formatador reais: presents em t=0 e
  t=1000 ms, fim em t=1007 ms; a linha diz **t=0 (o ultimo present)** e 1,007 s de cauda. O último present foi
  t=1000 e a cauda tem 7 ms. Os números representam o período, mas a classificação e a frase são falsas. O próprio
  W13 fixa a frase errada: t=5008 rotulado último present, embora o último seja t=5120.
  **Fecha quando:** distinguir no texto período final não lido (com intervalos fechados) da cauda sem present que
  o fecha; não chamar o início do período de último present. Conservar totais e limites corretos; ajustar W13 e
  cobrir mais de um present depois da última janela, com mutação que restaure a classificação falsa derrubada
  por asserção. Não se pede mudar o fechamento nem ratear eventos. Sem divergência com o pedido, é correção
  incompleta do mesmo B5, não novo bloqueante nem reabertura de D2.

**Rodou:** leitura de diff/fiação/testes/mutações/registro; sonda nova `g++ -O2` do hub e formatadores reais, por
suspeita do rótulo da cauda; `git diff --check`. **Conferido sem repetir:** 66 casos / 5.289 asserções nos três builds,
32/32 mutações, controle 0/15; msvc-check 3/3, 0 achados. **Não rodou:** harnesses/mutações/sanitizers relatados,
novo build do emulador, MSVC ou jogo. **[D] novos:** nenhum. **Fora do delta:** nada.

## 25. Parecer do diff da janela de Debug sobre `d89f3c5` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] aberto: Walk-B6.** Peça: `dcf8ee1`, contra pedido 21 e relato 23. Independente de B5.

**Verificado por leitura:** campo Qt, leitura/aplicação e persistência pela categoria Debugging estão ligados;
faixa 1–30 e padrão 4 na UI. `Begin` lê uma vez e copia a janela para a sessão; acumulador, linha ligado e cabeçalho
CSV usam a configuração da sessão. A alteração com o jogo aberto vale para a seguinte. A janela de BackStats
não foi alterada. O `perf-report` reconhece o tamanho da linha ligado: sonda dirigida com linha gerada pelo
`FormatWindowLine` real confirmou `FPS by window (4 s; ...)`. O XML foi lido; a UI não foi executada nesta revisão.

- **[B] Walk-B6 — o Setting elimina o valor inválido antes do erro e do fallback exigidos.**
  `settings.h` declara `Setting<u32,true>` com faixa 1–30. `Setting::LoadString` chama `SetValue`, que usa
  `std::clamp` em `settings_setting.h`; `GetValue` já retorna o extremo da faixa. Assim, `ChooseWindow` no Begin
  não vê o valor inválido: **0 vira 1 s; 31 vira 30 s**, ambos `in_range=true`, em vez de erro e padrão de 4 s
  do item 2 de 21. Não é erro da regra pura, mas da fiação da validação. Sonda com corpo real de `SetValue`
  extraído sem alteração, instanciado com a faixa da opção, e `ChooseWindow` real confirmou as duas conversões
  (2 entradas / 4 asserções). Não substitui teste completo do carregamento de configuração.
  **Fecha quando:** a entrada inválida real produz o erro exigido e seleciona 4 s; a UI pode continuar limitada
  a 1–30. Cobrir o caminho de carga/Setting até a seleção da sessão, além do teste puro, com 0 e 31; mutação
  que restaure o clamp silencioso deve falhar. Não se exige alterar o comportamento das demais opções.

**Rodou:** leitura de diff, Setting/carga, Qt/XML, testes/runner/registro; sondas dirigidas do Setting/ChooseWindow
acima e do parser com linha real; `git diff --check`. **Conferido sem repetir:** 67 casos / 5.315 asserções nos três
builds, work 36/36 (0/16), composite-owner 5/5 e staging-invalidate 7/7; msvc-check 4/6, 0 achados nos verificados.
**Não rodou:** harnesses/mutações/sanitizers relatados; build, Qt/UI, MSVC, jogo. **[D] novos:** nenhum.
**Fora do diff:** o clamp compartilhado foi lido para conferir a fiação nova; não se pede mudá-lo globalmente.

## 26. Decisão sobre os pareceres 24 e 25 e pedido de delta de Walk-B5 e Walk-B6 (planejador, 2026-11-12; sobre `86cdf28`)

- **Walk-B5 (correção incompleta): aceito.** O parecer mostra por sonda que `FormatWorkLine` chama de "cauda desde o
  último present" o período final inteiro não lido. **Delta:** o texto distingue o **período final não lido** (que pode
  conter intervalos fechados por presents) da **cauda sem present que a feche** (`open_partial`); o início do período
  não é chamado de último present. Totais e limites ficam como estão. Ajustar o W13; caso novo com mais de um present
  depois da última janela (o da sonda: presents em 0 e 1000 ms, fim em 1007 ms, cauda de 7 ms); mutação que restaure a
  frase antiga cai por asserção. Não muda o fechamento nem rateia eventos.
- **Walk-B6: aceito** (verificado: `settings.h` declara `Setting<u32, true>` com faixa 1 a 30, e o `Setting` com faixa
  limita o valor na carga; `ChooseWindow` nunca vê 0 nem 31). O pedido 21, item 2, exige erro e padrão de 4 s. **Delta:**
  a opção passa a ser declarada **sem faixa no `Setting`** (o valor lido do arquivo chega cru a `Begin`); a faixa 1 a 30
  continua no campo da aba Debug e em `ChooseWindow`, que é quem decide; valor fora da faixa gera a linha de erro do
  pedido 21 e a sessão usa 4 s. Teste do caminho de carga até a seleção (`LoadString` com `0` e `31` e depois
  `ChooseWindow`), além do puro; mutação que devolva a faixa ao `Setting` cai por asserção. Não muda o `Setting` comum
  nem outras opções. Se declarar sem faixa pedir outra coisa da UI ou da serialização, **pare e reporte**.
- Sem deixas novas. Os dois deltas voltam ao revisor só nos bloqueantes.

## 27. Relato: deltas de Walk-B5 e Walk-B6 (codador, 2026-11-12; `606e8af..56da84c`)

Dois commits, um por bloqueante, pela seção 26.

**Walk-B6, `3012c31` (janela; localizada).** `settings.h` declara `frame_stats_window_s` como `Setting<u32>` **sem faixa**,
com o comentário do porquê: o `Setting` com faixa prende o valor na carga (`settings_setting.h`, `SetValue` com
`std::clamp`), e 0 ou 31 chegavam a `Begin` como 1 ou 30. Agora o valor cru chega a `ChooseWindow`, que dá a linha de erro
de 21 e 4 s. A faixa 1 a 30 continua no `QSpinBox` da aba Debug. Nada muda no `Setting` comum nem em outra opção. **Pare se,
conferido:** a UI e a serialização não pediram nada além do campo (`Setting<u32>` sem faixa é o tipo de `serial_unit`;
`configure_debug.cpp` e `shared_translation.cpp` não mudaram). Efeito de UI, por leitura: um valor fora da faixa no
arquivo aparece no campo preso à faixa do `QSpinBox`, e só volta ao arquivo assim se o jogador aplicar a configuração.

- **Teste do caminho de carga:** `src/tests/video_core/frame_stats_setting.cpp` (também no `tests.exe`, `CMakeLists.txt`):
  o membro real de `Settings::Values` recebe `LoadString("0")`, `"31"`, `"7"` e `"30"`, como o carregador da
  configuração, e o valor vai a `ChooseWindow`, como em `Begin`: 0 e 31 chegam crus, saem fora da faixa e com 4 s.
- **Como roda na nuvem (lacuna local):** `tools/frame-stats-harness/setting.sh` compila o caso com o `settings.cpp` e o
  `settings_common.cpp` reais (o `settings.cpp` pede fmt 10, baixado uma vez como no `ir_suite.sh`; o logger e o sistema de
  arquivos que ele alcança ficam sem resolver, e o caso não os chama). `setting-mutants.py`, no executor comum, muta o
  `settings.h`. O build do harness principal (`-Werror`, fmt 9) não serve para esse caso. Linha em `tools/README.md`.
- **Verificação:** `setting.sh`: 1 caso / 11 asserções. `setting-mutants.py`: 2 de 2 por asserção (a faixa de volta ao
  `Setting`; padrão diferente de 4), controle 0 de 1. `msvc-check 8128e17` (antes do rebase sobre `606e8af`, que só trouxe docs): 2 arquivos, 2 verificados, 0 achados.

**Walk-B5, `56da84c` (D2; contrato).** `FlushWork` passa a dar também `last_present_t_us` (o último present da sessão, na
base do CSV). A linha do fim (`FormatWorkLine`) separa:
- **o período final não lido:** `periodo final nao lido de t=A ms (o fim da ultima janela) ao fim da sessao em t=B ms, C s`,
  com os intervalos fechados nele e os totais;
- **a cauda:** `cauda sem present que a feche, de t=L ms (o ultimo present) a t=B ms (D ms), nao e quadro: …`, com o
  trabalho de `open_partial`;
- o fecho: `Periodo final: o que nenhuma janela leu, com os intervalos fechados nele; a cauda e o intervalo depois do ultimo
  present; …`. Sem present, a cauda sai sem limites (já não havia início nem fim).

Totais, limites, fechamento e onde cada evento conta não mudaram.

- **Testes:** o W13 foi corrigido (o último present é t=5120 ms, não 5008; o período final tem 7 intervalos fechados e a
  cauda 7 ms). W16 é a sonda do parecer 24: presents em 0 e 1000 ms, fim em 1007 ms, nenhuma janela fechada; período final de
  0 a 1007 ms com 1 intervalo fechado, cauda de 1000 a 1007 ms (7 ms), e a frase antiga ausente.
- **Verificação:** `frame-stats-harness`, três builds: 68 casos / 5.331 asserções cada. `work-mutants.sh`: 40 de 40 por
  asserção, controle 0 de 17; novas: o início do período chamado de último present, a cauda a partir do início do período,
  `last_present_t_us` não preenchido, a duração da cauda igual à do período; `tail-says-present-to-present` passou a apontar
  para o fecho novo. `msvc-check` sobre o commit do B6: 2 arquivos, 2 verificados, 0 achados.

**`SELF-CHECK FAILED` do `perf_report` (pedido de passagem na caixa; reportado, não corrigido, porque a causa é outra).**
Não é a janela de 4 s contra os relatórios de 4 s da thread de trás: a conferência (`analyse`) só pega linhas `[FrameStats]`
com `begin + 5 <= t <= end`, o que com janelas de 4 s fica apenas mais conservador. **A causa (verificado na partida do
Ocarina `063707`, `docs/logs/2026-11-12-s13d-shaders-d89f3c5`; as do Bananza e do FE não estão no repositório e o branch
`logs` não existe mais no remoto):** `analyse` soma ao `t_ms` do CSV o horário da linha `[FrameStats] ligado` (o `Begin`,
7,544 s nessa partida), mas o `t_ms = 0` do CSV é o **primeiro present**, que nessa partida está em 15,48 s (as cinco
primeiras janelas dão 15,480 a 15,482 s: horário da linha menos a soma das durações). O CSV fica ~7,9 s adiantado em relação
aos relatórios, e a ferramenta mede outro trecho: na janela de 90 a 110 s, 469 quadros e 29,59 FPS com a âncora da
ferramenta, contra 603 quadros e 30,18 FPS com o primeiro present. No Ocarina estável a diferença fica abaixo dos 3% da
conferência; numa partida com transição (carga, troca de cena) passa, que é o que o `SELF-CHECK` acusou. **Afeta todos os
números por quadro da ferramenta** (FPS, draws por quadro, tempos por quadro) desde que ela existe, não só depois da janela
de 4 s. **Correção sugerida (não aplicada):** ancorar o CSV pela primeira linha de janela (horário da linha `#1` menos a
duração dela), ou fazer o `ligado`/a linha `#1` publicar o horário do primeiro present. Fica com o planejador.
**Decidido e aplicado pelo planejador (2026-11-12):** a primeira opção, com a mediana de todas as janelas fechadas e
a conferência trocada por duas exatas (`perf-ledger.md` 3, item 6).

**Não rodou:** jogo; a UI (o `.ui` e `configure_debug.cpp` não mudaram neste delta); `frame_stats_session.cpp` não mudou.

```text
Item: deltas de Walk-B5 e Walk-B6. Commits: `606e8af..56da84c` (2 commits). Relato: `ocarina-walk-design.md` 27.
Harnesses: frame-stats-harness 3 builds, 68 casos / 5.331 asserções; setting.sh 1 caso / 11 asserções.
Mutações: work-mutants 40/40 (controle 0/17); setting-mutants 2/2 (controle 0/1); por asserção.
msvc-check: 2 file(s): 2 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s) (cada commit).
Não compilou na nuvem: nenhum arquivo novo dessa lista; o settings.cpp compila no setting.sh.
Só o Windows confirma: a linha do fim com período final e cauda separados; 0 no arquivo dá erro e 4 s.
Custo esperado: nenhum.
Lacunas locais decididas: setting.sh e setting-mutants.py para o caminho de carga; o membro real de Settings::Values.
Parei por: fim da entrega.
```

## 28. Parecer do delta de Walk-B5 sobre `1cb859b` (revisor, 2026-11-12)

**Veredito: aprovado. Walk-B5 fechado; [B] abertos no delta: nenhum.** Peça: `56da84c`, contra pedido 26 e relato 27.
**Verificado por leitura:** `FlushWork` copia o último present real, relativo à origem do CSV, separado do início do
período. A linha identifica o período final não lido, seus intervalos/totais e, à parte, a cauda desde esse último
present, com duração própria e o trabalho de `open_partial`. O início do período já não é chamado de último present.
Sem present os limites continuam indisponíveis. Acumulação, conservação e fechamento não foram alterados.
W13 agora distingue t=5008 do último present t=5120; W16 cobre período de 1007 ms com intervalo fechado de 1000 ms
e cauda de 7 ms, incluindo o texto e ausência da frase anterior. As quatro mutações novas discriminam os erros
corrigidos. Quando nenhuma janela fechou, t=0 é o início da sessão de presents; “fim da última janela” é uma descrição
genérica desse limite, sem confundi-lo com o último present nem alterar o recorte publicado.
**Rodou:** só leitura de diff, formatação, testes/mutações e registro; `git diff --check`. **Conferido sem repetir:**
68 casos / 5.331 asserções em três builds; work 40/40, controle 0/17; msvc-check 2/2, 0 achados.
**Não rodou:** execuções relatadas, build, MSVC ou jogo. **[D] novos:** nenhum. **Fora do delta:** o problema de âncora
do `perf_report` já reportado em 27 não é resolvido por este delta e permanece com o planejador; não se atribui a
correção dele à aprovação de D2. A linha real do fim fica para a rodada Windows.

## 29. Parecer do delta de Walk-B6 sobre `1cb859b` (revisor, 2026-11-12)

**Veredito: aprovado. Walk-B6 fechado; [B] abertos no delta: nenhum.** Peça: `3012c31`, contra pedido 26 e relato 27.
**Verificado por leitura:** só esta opção deixa de ter faixa no `Setting`; `LoadString`/`SetValue` passam 0 e 31 crus
até `ChooseWindow`, que seleciona 4 s com `in_range=false`. `Recorder::Begin` já usa esse resultado para o erro e
para configurar a sessão. O campo Qt continua em 1–30; outras opções e o `Setting` comum não mudaram. Não houve
mudança de formato nem de outra thread leitora.
O caso novo usa o membro real de `Settings::Values`, carrega texto e chama a seleção da sessão, em vez de apenas
simular o clamp. Cobre padrão, 0/31 e 7/30; a mutação restaura a declaração com faixa no header real. O harness liga
os settings reais; os símbolos não resolvidos de log/FS ficam fora do caminho exercitado, limitação declarada,
sem contar crash como mutação derrubada. O teste também foi incluído no `tests.exe` e a ferramenta registrada.
**Rodou:** só leitura de diff, carga/seleção, UI preservada, CMake, runners/mutações e registro; `git diff --check`.
**Conferido sem repetir:** setting 1 caso / 11 asserções; 2/2 mutações, controle 0/1; msvc-check 2/2, 0 achados.
**Não rodou:** execuções relatadas, UI/Qt, build MSVC ou jogo. **[D] novos:** nenhum. **Fora do delta:** nada.
A linha de erro e o fallback no log real continuam para a rodada Windows.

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

## 33. Parecer do diff de D5 sobre `a34ce4a` (revisor, 2026-11-12)

**Veredito: bloqueado. [B] abertos: Walk-B7, Walk-B8.** Peça: `9e34611`, contra o pedido 30 e o relato 31.
Todos os bloqueantes desta revisão estão abaixo. D4 independe deles e está aprovado em 32.

**O que confere (verificado por leitura):** `puller.cpp` mantém o dreno completo antes de acessar o rasterizador e
mantém `ReleaseFences(true)`, releitura da palavra e duração anterior de `acquire_fence_ticks`; o diagnóstico fica fora
desse timer. `FenceManager` mantém as operações, espera e ordem de execução anteriores. O contador em voo sobe com o
`guard` preso antes de acordar a thread e desce depois das operações; inclui o fence já retirado da fila. `mode` é
constante durante o processo, portanto ligar/desligar em tempo de execução não desequilibra esse contador.
`DiagnosticFenceWork` acessa o estado do dono após o dreno; cache mutexes e `flush_guard` das queries protegem os estados
compartilhados. `IsQuiet` ignora apenas a marca de coalescência isolada, cujo callback já executou; operações diferidas
continuam tornando o estado pendente. Backend sem implementação é unknown. Nenhuma espera é pulada.
Os contratos envolvidos são memória (caches/publicação) e sincronização (acquire/fences), `architecture-plan.md` 2.2;
o diff acrescenta observação nos contratos existentes, sem política nova.

- **[B] Walk-B7 — lote iniciado é contado como lote entregue (verificado).**
  Em `query_cache/query_cache.h:574–587`, `PopAsyncFlushes` incrementa `delivered_query_batches_total` **antes** de
  executar os `PopUnsyncedQueries`. A thread de fences pode parar entre esse incremento e a conclusão do lote;
  `puller.cpp:256` lê então o total já incrementado, e `ReleaseFences(true)` espera esse trabalho terminar
  (`fence_manager.h`, `ReleaseThreadFunc`: Pop antes de executar as operações). A subtração de `puller.cpp:267`
  dá zero apesar de o lote terminar durante a espera. No caminho de samples, `vk_query_cache.cpp`,
  `SamplesStreamer::PopUnsyncedQueries`/`Complete`, ainda há locks, sincronização e resultados por completar depois
  do incremento. A contagem não é uma marca de conclusão/publicação.
  **Sonda nova:** corpo real de `QueryCacheBase::PopAsyncFlushes` extraído sem alteração, C++20 `-O2`, stats ligado,
  um streamer substituto retido por condition_variable dentro de `PopUnsyncedQueries`. Captura do baseline após entrar
  no streamer, liberação e join: contador antes da conclusão **1**, lote concluído no intervalo **1**, delta **0**.
  É sonda da fronteira do contador com dependências substitutas, não execução Vulkan nem prova de ocorrência no jogo.
  **Fecha quando:** o total representa a conclusão da entrega que o relatório declara, com teste do lote já iniciado
  antes do baseline e concluído durante a espera; a mutação que antecipa o incremento deve falhar. Explicitar se a
  fronteira é resultado pronto no host ou publicação na memória do jogo. Contar lotes em vez de reports pode continuar
  sendo uma unidade declarada; antecipar a conclusão não pode. Rever também o ponto de publicação das operações que
  seguem o Pop, sem mudar a ordem funcional para satisfazer a estatística.
- **[B] Walk-B8 — tamanho reservado da textura é apresentado como bytes escritos (verificado).**
  `texture_cache.h:1088–1090` soma `image.guest_size_bytes` após `SwizzleImage`. Esse tamanho vem de
  `image_base.cpp`, construtor, e `util.cpp`, `CalculateGuestSizeInBytes`; para `ImageType::Linear` é pitch × altura
  em blocos. Já `SwizzlePitchLinearImage` escreve apenas width × bytes por pixel em cada linha, deixando o padding.
  Exemplo alcançável pelo ramo linear: RGBA8, largura 4, altura 2, pitch 32: **32 B escritos**, **64 B contados**.
  **Sonda nova:** corpos reais de `SwizzlePitchLinearImage` e `CalculateGuestSizeInBytes` extraídos sem alteração,
  C++20 `-O2`; descritor linear acima, MemoryManager substituto somando os WriteBlockUnsafe e helpers de RGBA8
  substitutos: confirmou **32 contra 64**. Sem GPU, sem medir frequência desse formato no Ocarina.
  O ramo block-linear também pode incluir stride entre camadas; conferir a unidade em todos os layouts, não só neste
  exemplo. **Fecha quando:** os bytes publicados no relatório correspondem às escritas reais dos caminhos suportados,
  com caso de pitch maior que a linha e mutação que volta a usar o tamanho reservado; ou o planejador redefine
  explicitamente essa métrica como tamanho/estimativa de imagens entregues, com nome e limites coerentes no log e
  no pedido. O contador atual não cumpre os “bytes entregues à memória do jogo” da seção 30.
- **[D] Walk-D10 — “quieto” é observação de trabalho pendente, não prova de que eliminar a espera seja seguro.**
  (Verificado) a leitura é sequencial, enquanto a thread de fences pode concluir trabalho; sem nova produção pela trás,
  isso pode superestimar pending. O fence de controle da espera anterior só sai de in-flight após callback e manutenção
  do ring, podendo ainda ser visto depois de a frente acordar. Não inferir trabalho útil só de pending.
  A amostra de estado precede o baseline dos totais, então trabalho pode terminar entre as duas; zero no intervalo não
  prova ausência de trabalho na amostra. Alternativa: declarar esse limite ao analisar C-1 e investigar separadamente
  os efeitos da submissão/invalidação antes de propor pular espera. O comentário `IsQuiet` (“only invalidate”) não
  descreve toda a chamada atual: `WaitPendingFences(true)` ainda cria fence de controle no Vulkan.
- **Fora do diff:** nada crítico independente encontrado; os caminhos de swizzle e de conclusão de queries foram
  seguidos para conferir os novos pontos de contagem, e os defeitos acima são introduzidos pelos novos contadores.

**Rodou:** duas sondas novas acima, cada uma com asserções e saída esperada, compiladas em `-O2`; leitura dos testes,
chamadores, snapshot, relatórios e contadores; diff check com CRLF permitido, limpo. Nenhuma mudança de produção mantida.
**Não rodou:** não repetidos os resultados conferíveis de 31/validation-log: FrameStats 74 casos / 5.376 asserções em
três builds, D5 7/7 mutações com controle 0/1; fence harness 9/9 execuções de 6 casos / 21 asserções,
query-publication run.sh saída 0; msvc-check 12/12, zero achados. Esses testes não cobrem os dois pontos de contagem
reais acima. Sem build/link Vulkan, MSVC, jogo ou A/B: Windows devido; custo D5 ainda não medido. O retorno ao revisor
é só o delta de Walk-B7/B8 e o que a correção tocar, sem repetir D4.

## 34. Decisão sobre os pareceres 32 e 33 e pedido de delta de Walk-B7 e Walk-B8 (planejador, 2026-11-12; sobre `e9011bf`)

- **D4 aprovado (parecer 32).** Walk-D9 (custo por método sem medida): fica para a rodada, que compara o FPS da vista
  com os ~28 de `084755`.
- **Walk-B7: aceito.** O total de lotes de query sobe antes de o lote terminar; um lote iniciado antes da leitura de
  base e concluído durante a espera conta zero. **Delta:** o incremento passa para depois da conclusão do lote; o
  relatório diz a fronteira (resultado pronto no host, não publicação na memória do jogo, se for essa); teste com o
  lote já iniciado antes da base; mutação que antecipa o incremento cai por asserção. Sem mudar a ordem funcional.
- **Walk-B8: aceito, pela segunda saída do parecer.** O que a decisão de C-1 precisa é saber **se** a espera entrega
  algo e a ordem de grandeza, não o byte exato. **Delta:** a métrica de textura é renomeada no log e no relato para
  "tamanho no jogo das imagens entregues (teto: inclui o padding de imagens lineares)", e o pedido da seção 30 passa a
  ler-se assim; os bytes de buffer continuam exatos. Sem mudar a conta.
- **Walk-D10** (quieto não prova que pular a espera é seguro): de acordo; é o que o desenho de C-1 terá de provar.
- Volta ao revisor só o delta dos dois bloqueantes.

## 35. Relato: delta de Walk-B7 e Walk-B8 do D5 (codador, 2026-11-12; `ddd714c..4a18c53`)

Dois commits, um por bloqueante, como pede a seção 34. Nenhum muda a espera nem a ordem da publicação de queries.

**Walk-B7, `74c25a1`: o lote de queries conta depois de terminar.**
- `QueryCacheBase::PopAsyncFlushes` roda o laço dos streamers dentro de `FenceWaitStats::RunQueryBatch(run, delivered)`
  (cabeçalho puro). A função roda o lote e **só depois** soma 1 em `delivered_query_batches_total`; com as
  estatísticas desligadas o ponteiro é nulo e nada é contado.
- O laço é o mesmo de antes, movido para dentro da lambda: mesma ordem de dependências e mesmos `PopUnsyncedQueries`.
- **Fronteira:** "todos os `PopUnsyncedQueries` do lote retornaram", isto é, o resultado concluído no host. Não é a
  escrita na memória do jogo, que depende do streamer e das operações do fence que vêm depois. A linha passa a dizer
  `query batches completed on the host/s`.
- **Teste** `A query batch started before the baseline counts once it completes during the wait` (`fence_wait_stats.cpp`):
  - uma thread entra no lote e fica presa numa variável de condição;
  - a principal lê a base com o lote já iniciado, solta o lote e espera a thread terminar;
  - a diferença tem de ser 1. Também confere que, com o ponteiro nulo, o lote roda sem contar.
- Mutações, 2 de 2 por asserção, controle 0: contar antes de rodar (a do parecer); nunca contar.

**Walk-B8, `4a18c53`: os bytes de imagem viram "tamanho no jogo", teto, à parte dos de buffer.** A conta não mudou.
- Os totais que nunca são zerados ficam três:
  - `delivered_buffer_bytes_total`: exato; as cópias do `buffer_cache.h` e os downloads de buffer do `texture_cache.h`;
  - `delivered_image_guest_bytes_total`: o `guest_size_bytes` das imagens escritas de volta;
  - `delivered_query_batches_total`.
- A espera soma cada um no seu contador; `FenceWaitStats::Totals` ganhou `quiet_image_bytes` e `pending_image_bytes`.
- **Linha nova:** `… delivered by pending waits N buffer download bytes/s, M guest-size bytes of images written back/s (a
  ceiling: it includes linear padding) and K query batches completed on the host/s; by quiet waits … buffer bytes/s, …
  image bytes/s and … batches/s`.
- Mutações do texto, 2 de 2 por asserção, controle 0: imagem somada como buffer; imagem das esperas quietas perdida.
- **Leitura de 30 com a decisão 34:** "bytes de download que a espera entregou" passa a ser "bytes de buffer, exatos, e
  tamanho no jogo das imagens entregues, teto". O texto da seção 30 não foi editado: é do planejador.

**Verificação:**
- `frame-stats-harness`, 3 builds (`-O2`, TSan, ASan+UBSan): 75 casos / 5.380 asserções cada. O caso novo roda sob TSan
  sem aviso.
- `msvc-check` (base `a4db79c`): 8 de 8 verificados, 0 achados.
- O `fence_manager.h` não mudou neste delta, então o `query-publication-harness` não foi repetido.

**Não compilou na nuvem:** `back_thread_stats.cpp` e os templates de `query_cache.h`, `buffer_cache.h` e
`texture_cache.h` (todos no `msvc-check`).

**Windows:** a linha `Acquire fence waits (D5)` com os três campos novos, no Ocarina parado na saída da cabana (o roteiro
da seção 30).

```text
Item: delta de Walk-B7 e Walk-B8 (D5). Commits: `ddd714c..4a18c53` (2 commits). Relato: `ocarina-walk-design.md` 35.
Harnesses: frame-stats-harness: 75 casos / 5.380 asserções, 3 builds.
Mutações: Walk-B7 2/2, Walk-B8 2/2, por asserção; controle 0 de 1 em cada.
msvc-check: 8 file(s): 8 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: back_thread_stats.cpp; templates de query_cache.h, buffer_cache.h, texture_cache.h.
Só o Windows confirma: a linha "Acquire fence waits (D5)" com os campos novos.
Custo esperado: nenhum caminho por draw tocado; com as estatísticas ligadas, um contador a mais por imagem entregue.
Lacunas locais decididas: RunQueryBatch como função pura (o QueryCacheBase real não compila em nenhum harness); downloads de buffer do texture_cache contados como buffer.
Parei por: fim da entrega.
```


## 36. Parecer do delta de Walk-B7 e Walk-B8 sobre `8580e7` (revisor, 2026-11-12)

**Veredito: aprovado. Walk-B7/B8 fechados; [B] abertos no delta: nenhum.** Peças `74c25a1`, `4a18c53`, contra
pedido 34 e relato 35. Só os bloqueantes e o que o delta toca; D4 e o resto do D5 não foram reabertos.

**Walk-B7 (verificado por leitura):** `QueryCacheBase::PopAsyncFlushes` conserva a retirada da máscara, retorno de
máscara zero e o laço de dependências/PopUnsyncedQueries, agora na lambda de `RunQueryBatch`. O incremento vem depois
de a lambda retornar. Desligado, o ponteiro nulo só retira a contagem. O teste retém a thread já dentro do lote antes
do baseline, libera e exige delta 1 após join, cobrindo a janela do parecer; inclui ponteiro nulo. O log declara a
fronteira “completed on the host”, sem alegar escrita na memória do jogo, como o pedido 34 permitiu.

**Walk-B8 (verificado por leitura):** buffer_cache e os downloads de buffer do texture_cache somam bytes exatos em
`delivered_buffer_bytes_total`; imagens somam guest_size_bytes em total próprio. Puller lê/subtrai os três totais e
NoteAcquireFenceWait/Report mantêm a separação de buffer, imagens e lotes, nos ramos quiet/pending. O relatório diz
tamanho no jogo e teto incluindo padding linear; essa é a segunda saída autorizada em 33/34, sem alterar a conta
nem o swizzle. A soma de imagem não é mais apresentada como bytes exatos escritos. A espera e a ordem funcional
permanecem as anteriores.

- **[D] Walk-D11 — comentário antigo de Totals:** quiet_batches ainda diz “published”; a fronteira agora é lote
  concluído no host. Alternativa: alinhar esse comentário ao RunQueryBatch e ao texto do relatório. O log já é correto.
- **Fora do delta:** nada. Walk-D9/D10 continuam devidos como antes (custo e limites da amostra quiet/pending).

**Rodou:** leitura completa do delta, teste e fiação; diff check com cr-at-eol, limpo, formato CRLF preservado.
**Não rodou:** sem repetir FrameStats 75 casos / 5.380 asserções em três builds, mutações B7 2/2 e B8 2/2 por
asserção com controle 0/1 em cada, msvc-check 8/8 sem achados (35/validation-log). Sem build dos templates/cache,
back_thread_stats.cpp, MSVC, GPU, jogo ou A/B; os arquivos citados só passaram pelo msvc-check relatado. O harness de
fences não foi repetido pelo codador nem por mim: fence_manager.h não mudou. A linha nova ainda pede Windows.


## 37. D4 e D5 no Windows (planejador, 2026-11-12, noite; `0edacc7`, partida `180606`, parado na porta da cabana)

Partida em `docs/logs/2026-11-12-porta-0edacc7/`, perfil `base`, 27,75 FPS. Relatórios de 71 e 75 s do log (medido,
uma partida; as outras duas da rodada dão a mesma forma).

- **D4, destino dos `draw.end` (por segundo, e por quadro a 27,75 FPS):**

  | Destino | Por segundo | Por quadro |
  | --- | --- | --- |
  | desenhou | 46.192 | ~1.665 |
  | retorno cedo, condição falsa | 11.236 | ~405 |
  | retorno cedo, `count` zero | 831 | ~30 |
  | retorno cedo, instância zero, execução falhou, outro | 0 | 0 |
  | **instâncias acumuladas** | **312.602** | **~11.260** |

  Os draws diferidos são 1.012/s, com 313.614 instâncias/s, ~310 por draw.
- **Leitura de D4 (hipótese de custo; o volume é medido):** os pares vazios (`count` zero), que eram a premissa de
  C-2, são só ~30 por quadro. **O volume está no acúmulo de instâncias:** ~11 mil pares `draw.begin`/`draw.end` por
  quadro chegam pelo anel e a trás os processa um a um, para fechar ~3 draws instanciados. É o candidato natural ao
  `other busy` (27% da trás nesta partida). **C-2 muda de alvo:** tornar barato o par que só acumula instância (na
  frente, ou em lote), em vez dos pares vazios. Antes do desenho: como as referências tratam esse par
  (`perf-ledger.md` 6, itens 9 e 16, `split_batch` do Fritchii) e quanto o par custa no perfil (`DrawManager` fora do
  `ProcessDraw`).
- **D5, esperas forçadas de fence nos acquires:** 55/s quietas e 138/s pendentes, nenhuma desconhecida. As pendentes
  aparecem por fences em voo (39/s), operações não confirmadas (55/s), flushes confirmados (39/s) e flushes não
  confirmados (110/s); uma espera pode ter mais de um motivo. **As pendentes entregam ~41 MB/s de download de buffer**
  e 0 bytes de imagem.
- **Leitura de D5:** só as quietas (~28%) são o caso seguro de C-1: a espera não entrega nada. As pendentes entregam
  dado real, e pular a espera nelas pede saber se o leitor precisa desse dado, que é a pergunta de C-3. O teto de C-1
  cai para ~28% do que `perf-ledger.md` M.2.1 estimava (hipótese).
- **O que derrubaria:** o par de instância sair barato no perfil (aí o `other busy` está em outro lugar); as esperas
  quietas não custarem o que o teto supõe.

## 38. C-2 refeito pelo D4: a frente não manda à trás as escritas do laço de instância que ela ignora (planejador, 2026-11-13; rascunho para revisão; sobre `8e52e87b`)

**Problema (medido em 37, D4):** parado na porta da cabana, ~11 mil pares `draw.begin`/`draw.end` por quadro só acumulam
instância; a trás processa cada escrita do par para fechar ~3 draws instanciados. É o candidato ao `other busy` (26% da
trás, ~7 ms por quadro em `8a93fa6`; a parte que o par leva é hipótese).

**Referência (lida em Fritchii `fritchii-v5.8.4`, `4f5c531`, commit `bd27dc7`, porte do zortos293/Lichii#178; nada rodou):**
a frente acompanha se a trás está num laço de instância (`draw.begin` com `instance_id` `Subsequent` entra; `First` e os
`draw_inline_index`/`inline_index_*` saem) e **não manda** três escritas que a trás ignoraria:
- `draw.end` dentro do laço, com o mesmo valor do registrador e a sombra mantida (no laço o `DrawEnd` não desenha; o draw sai
  no `draw.begin First` seguinte ou na primeira escrita fora do laço);
- `vertex_buffer.first` e `vertex_buffer.count` com o mesmo valor (o gerenciador de draws só os guarda).
O `draw.begin` em várias palavras é seguido palavra a palavra (a trás roda cada uma). Medida deles: o Ocarina manda ~520 mil
`draw.end` e ~390 mil `vertex_buffer.count` repetidos por segundo.

**Aqui (lido em `maxwell_3d.cpp` `FrontWrite`/`FrontCallMultiMethod` e `draw_manager.cpp`):** o `FrontWrite` já descarta
escrita **não executável** com o mesmo valor (`!execution_mask`), mas `draw.end` e `vertex_buffer.first/count` são
executáveis e sempre vão ao anel. No `DrawEnd` da trás, modo `Instance` sem `force_draw`, só a estatística D4
(`NoteAccumulated`) roda; `vertex_buffer.first/count` caem no `break` do `ProcessMethodCall`.

**Mecanismo (porte próprio):** `FrontState` ganha `instance_loop`; `FrontTrackInstanceLoop` e `FrontSkipsLoopWrite` como na
referência, chamados no `FrontWrite` antes do envio e no `FrontCallMultiMethod` (palavra a palavra para `draw.begin`), com
`Replay` lendo a sombra. Sem a chave de experimento da referência: a regra é exata (a trás não faria nada com a escrita).

**O que muda de propósito:** o contador D4 de instâncias acumuladas deixa de contar os `draw.end` não enviados. O relato diz,
e a linha D4 passa a dizer "na trás" (ou a frente conta os pulados, se for barato).

**O que não muda:** o draw instanciado (contagem e momento), os draws de fora do laço, o índice (`index_buffer.*` continua
indo sempre, porque marca o índice sujo), a ordem do anel.

**Riscos que o revisor deve olhar:** a frente e a trás discordarem sobre estar no laço (um caminho que muda o modo do
gerenciador de draws e a frente não acompanha: macros que escrevem `draw.begin` na trás? o `DrawTexture`? o `Clear`?); a
sombra em `Replay`; `draw.end` com valor diferente (vai sempre).

**Testes:** a frente não compila na nuvem inteira; o desenho pede um cabeçalho puro com o rastreador de laço e a decisão de
pular (entrada: método, valor, estado; saída: pula ou não), testado contra uma réplica do `DrawManager` da trás numa
sequência aleatória de escritas (oráculo: mesmo draw, mesma contagem de instâncias, com e sem os pulos). Mutações: não sair do
laço no `First`; pular `draw.end` fora do laço; pular com valor diferente.

**Medida no Windows:** Ocarina parado na porta e andando: `other busy`, trás por draw e FPS contra a partida anterior; D4 com
os mesmos draws por quadro (prova de que nada some); imagem igual.

**Fase 2, depois da medida (não entra agora):** `c51c24f` bit 2 da referência (grupos idênticos de laço como uma entrada
`DrawBatch` no anel). Só se a fase 1 deixar o par ainda caro.

**Classe:** contrato (protocolo frente/trás do split), localizado num arquivo. Desenho passa pelo revisor antes do codador.

## 39. P-2a: o envio da imagem nova que a cópia de um alias escreve inteira é pulado (planejador, 2026-11-13; rascunho para revisão; sobre `d46a0fbf`)

**Problema (medido, `gpu-contract-inventory.md` 7.10.33, D1):** andando, 57% a 78% dos bytes enviados à imagem nova têm uma
cópia de alias que escreve a imagem inteira; o caso maior é o alvo `D32_FLOAT` da sombra de resolução dinâmica, 6 a 14 MiB
e 8 a 14 ms por envio. O envio sai e a cópia o sobrescreve antes de qualquer leitura.

**Referências (lidas; nada rodou):**
- Fritchii `fritchii-v5.8.4` (`4f5c531`), `texture_cache.h` `JoinImages`, `overwritten_by_copies` (bit 2 do `EDEN_NX2_EXP8`,
  `7d75f913`): **prevê antes do envio**, refazendo a conta que o `AddImageAlias` fará (`FindSubresource` com
  `RelaxedOptions::Size | Format`, extensão menor das duas na base achada), só para imagem 2D de um nível, uma camada, uma
  amostra, sem esparsa, convertida nem decodificação assíncrona, e alias de mesmo tipo, bytes por bloco e `astc_opaque`.
- O mesmo predicado tem um ramo para cópia que **não** é de alias (sobreposição escrita pela GPU, na base 0): ele devolve
  "cobre" sem conferir o tamanho da sobreposição. **Não entra aqui** (suposição da referência: uma sobreposição menor que a
  imagem nova deixaria lixo fora dela; D1 não mediu esse caso).
- Eglantine `7795aac2a` (lido antes, D1 seção 2): mesma ideia.

**O que temos:** `texture_cache/alias_cover.h` (`IsCopied`, `WritesWholeImage`), o predicado de D1, que olha as cópias
**reais** que o `AddImageAlias` produziu. Em `JoinImages` ele roda depois dos aliases e antes das cópias; o envio
(`RefreshContents`) roda antes dos aliases, seguido de `ScaleUp`/`ScaleDown`.

**Mecanismo (porte próprio, exato):**
1. **Previsão antes do envio**, como a referência, num cabeçalho puro (`alias_cover.h` ganha `PredictsWholeAliasCopy`, com
   as condições acima, só o ramo de alias).
2. Com previsão positiva, o envio é pulado como no caminho do clear que cobre (7.10.11): `CpuModified` limpo, `TrackImage`,
   `TransitionImageLayout`.
3. **Conferência depois dos aliases:** o `WritesWholeImage` de D1 roda sobre as cópias reais. Se a previsão disse "cobre" e
   a conferência disse "não", o envio é feito ali, **antes** do laço de cópias (a ordem envio → cópias continua), e um
   contador de "previsão errada" sobe com aviso limitado. O codador confere que `RefreshContents` vale depois de
   `ScaleUp`/`ScaleDown` (a imagem pode estar reescalada); se não valer, para e reporta (o desenho passa a reordenar os
   aliases antes do envio).
4. Contadores na linha da resolução de views (P8): envios pulados por cópia e bytes, previsões erradas.

**O que não muda:** o conteúdo da imagem depois das cópias; o caminho do clear (o clear tem prioridade, como na referência);
imagens com mais de um nível, camada ou amostra; a política `contained_images`.

**Classe:** contrato (cache de texturas, `JoinImages`). **Testes:** `clear-cover-harness` (já cobre `alias_cover.h`): a
previsão contra o `WritesWholeImage` sobre cópias montadas como o `AddImageAlias` as monta, em casos de mesmo tamanho, alias
maior, menor, com largura arredondada a 16, formato diferente e mais níveis; mutações: aceitar alias menor; ignorar bytes
por bloco; tirar a conferência (o caso "previsão errada" passa a deixar a imagem sem conteúdo).

**Medida no Windows:** Ocarina andando (o ponto do 7.10.33): envios por segundo e bytes, a cauda (quadros acima de 40 ms
por minuto), FPS; previsões erradas em zero; imagem igual. FE na praça como controle.

**Depois (P-2b, outro desenho):** alvo substituído por outro de forma diferente morre sem download (Fritchii `8921f9b`,
`EXP58`), para a memória que cresce ao andar.

## 40. C-3: acquire respondido sem drenar a trás (planejador, 2026-11-13; pré-desenho com as referências; sobre `9df04f80`)

**Problema (medido, partida `075604`, `8a93fa6`, uma partida):** a frente drena a trás em todo acquire de semáforo: 2.973/s
(338 ms/s de frente esperando) e 962/s nativos; mais 24.149/s de leitura de memória por macro (270 ms/s). Dos acquires
nativos, **1.535/s já estavam satisfeitos antes do dreno**. A trás fica parada ~8 ms por quadro esperando a frente (`not busy`);
quanto disso vem dos drenos é hipótese.

**Referências (Fritchii `fritchii-v5.8.4`, `4f5c531`, lidas; nada rodou):**
- `547ce11` (porte de zortos293/Lichii#231, `EDEN_NX2_SEM_FAST`): `SemaphoreReadableNow` responde o acquire pela palavra
  quando ela está "corrente" (nenhuma escrita na fila da trás nem da GPU que a frente conheça pode mudá-la); as sondagens de
  um acquire em espera também. Medida deles no Ocarina: drenos do acquire 4.165/s → ~50/s, frente esperando 618 → 434 ms/s,
  50 → 53 a 55 FPS (i9-13900K, RTX 4090, movendo).
- `abbe465` (zortos #179): acquire `SEM_EXECUTE` sem dreno; as releases anotam o valor na fila.
- `f33124b` (`EXP34`, padrão 1): a resposta "satisfeito" não vale quando a frente sabe de uma escrita na fila para a palavra
  (release da frente, `SEM_EXECUTE`, report 3D ou compute) — um reset na fila deixaria passar um canal antes do produtor, e a
  nota liga isso à imagem lavada/estourada do Castle Town. Pontos cegos declarados lá: a release de conclusão de QMD sem a
  previsão (`EXP13`) e a tabela de 64 releases na fila.
- `2416f65`: experiências mais agressivas (aprender endereços) cortam 95% dos drenos **sem mudar o tempo de quadro quando a
  trás é o limite** — o mesmo caso daqui.

**Decisão de rumo:** portar `547ce11` com a guarda de `f33124b` (só a forma exata: escrita conhecida na fila → caminho
drenado), sem as experiências de aprendizado. O ganho esperado é a sobreposição frente/trás, não trabalho da trás; com a
trás no limite, pode render pouco (o `2416f65` diz isso; o `547ce11` mediu FPS). Por isso **C-2 vem antes** (trabalho da
trás).

**Falta para fechar o desenho (antes do revisor):** ler a nossa fila de releases da frente (o que o `NoteRelease`/
`LastRelease` dos contadores D já sabem) contra a `queued_releases` da referência; dizer como a frente sabe de uma escrita
de QMD na fila; o caminho dos acquires suspensos (`suspended 192/s`); o teste puro da decisão "corrente" com mutações (reset
na fila; escrita da GPU na página).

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

## 42. Relato: C-2 implementado (subagente codador, conferido pelo planejador; 2026-11-13; `76302258`, `84c9e69c`)

**Sem revisão do revisor: pendente antes do `main`.** Desenho: 38 com 41.1.

- **`76302258`:** `engines/front_instance_loop.h` (`FrontInstanceLoop::Tracker`, puro), o teste e o `cq-harness`. Sem
  efeito no emulador.
- **`84c9e69c` (código do emulador):** `FrontWrite` deixa de mandar `draw.end` dentro do laço e `vertex_buffer.first/count`
  repetidos; contador `draw_end_not_sent` na linha D4 ("on the back … not sent by the front …").
- **Desvio do desenho, aceito (achado do subagente, verificado por ele em `gpu_split.cpp` `Execute`):** toda escrita
  executável que a trás roda consome antes o *sink* de métodos do motor, e isso pode emitir um draw diferido. Pular um
  `draw.end` com uma escrita não executável esperando no sink mudaria o momento desse draw. Entra uma segunda guarda,
  `sink_pending`: nada é pulado enquanto ela está ligada. **Consequência para o ganho:** se o jogo intercala escritas de
  estado dentro do laço, o `draw.end` seguinte é mandado; o contador novo diz quanto sobra.
- **Pontos que zeram o estado da frente:** entrada multi-método a partir de `NUM_REGS`; todo bind do motor
  (`SetNativeTuringMacroMode`); recriação do estado da frente. Troca de canal não precisa (cada canal tem o seu `Maxwell3D`).
- **Conferido para o requisito 4 de 41.1 (relato):** os três registradores não estão em nenhuma tabela de flags sujas;
  `is_last_call` só é lido para `inline_data`; CmdDiag e list diag não dependem deles; D3 conta menos repetições (só
  estatística); as flags de falha nativa mudam só no caso da flag posta pela frente para semáforo não suportado (limpa um
  método depois).
- **Rodou (subagente):** `cq-harness`, caso `[front-instance-loop]`: 6 casos dirigidos e 400 sementes de 300 passos contra
  uma réplica da trás (1.684.059 asserções, `-O2` e ASan+UBSan); 8 mutações de C-2 derrubadas; `frame-stats-harness` 75
  casos (linha D4); `msvc-check` 0 achados. **Conferência do planejador:** leitura do cabeçalho inteiro e da fiação em
  `FrontWrite` (o pulo vem antes de qualquer mudança do estado da frente).
- **Não compila na nuvem:** `maxwell_3d.cpp`, `back_thread_stats.cpp`.
- **Fora do escopo, deduzido (não visto em jogo):** se um canal nativo religar o motor 3D como `MAXWELL_B` com o split
  ligado, os métodos passam sem a frente ver e a cópia de registradores da frente (`fs.regs`) fica velha; isso já afeta o
  descarte de mesmo valor que existia. Item para o revisor olhar (crítico só se ocorrer).
- **Rodada:** `windows-pending.md`, linha "C-2".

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
