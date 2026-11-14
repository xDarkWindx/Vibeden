# Variáveis de ambiente

Lista conferida contra o código em 2026-11-10 (`grep -rhoE '"EDEN_[A-Z0-9_]+"' src`, mais os `getenv` de `src/`; nenhuma
variável entrou ou saiu desde 2026-11-09). Toda variável
nova entra aqui no mesmo commit que a lê (`AGENTS.md` 4). Desde 2026-11-03 o fork não segue mais upstream, e o código de
diagnóstico da fase de bring-up foi removido (capturas, traces, profilers, experimentos A/B antigos); as notas antigas que ainda
citam essas variáveis estão em `docs/history/`.

**O que o log mostra de cada uma.** As duas políticas da L4 saem na linha `[Policy] effective`. A linha `[Policy] observed`
mostra o valor cru, sem interpretar, só das dezesseis chaves de `kObservedNames` (`core/policy_registry.h`): `EDEN_GPU_SPLIT`,
`EDEN_GPU_HIGH_PARTS`, `EDEN_NX2_MACRO_REFRESH`, `EDEN_FLUSH_DRAWS`, `EDEN_MME_JIT`, `EDEN_NATIVE_FRONTEND`,
`EDEN_INLINE_DEFER`, `EDEN_NX2_RESETFIX`, `EDEN_NX2_VDEC_EOS_RELEASE_NOW`, `EDEN_NO_HEAP_REUSE`, `EDEN_TEXTURE_TABLE_STATS`,
`EDEN_NX2_AV1_DECODER`, `EDEN_QUERY_SEGMENT_VALUES` (as duas também logam a própria configuração efetiva quando o caminho roda),
`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB`, `EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB` (o cache de buffers
loga sempre `[NativeStorage] windows`, com ou sem as chaves) e a removida `EDEN_CPU_WRITE_PAGES`. **Ficam fora dela** `EDEN_BACK_THREAD_STATS` e `EDEN_LIST_DIAG` (anúncio próprio) e
`EDEN_WINDOW_TITLE`. O `.info` que o `vibeden.ps1` grava ao lado do log lista as variáveis do perfil. O `run` do script avisa
(na tela e no `.info`) quando o perfil define uma `EDEN_*` que o código da árvore não lê; os perfis de exemplo dos braços
dos A/B em aberto estão em `tools/windows/vibeden.local.example.psd1`.

### Políticas (L4, onda 1)

| Variável | Efeito |
| --- | --- |
| `EDEN_POLICY=nome=modo,...` | `held_write_grain=grain-4/legacy-64`, `held_write_merge=on/off`, `contained_images=discard/keep`, `native_gpu_time=nanoseconds/legacy-ticks`, `buffer_table_depth_on_color=null/bind`, `barrier_noop_fallback=on/off`, `texture_handle_float_arm=accept/refuse`, `native_table_pointers=bind/direct/off`, `native_form_bits=warn/refuse`, `alias_copy_upload=skip/upload`, `front_instance_loop=on/off`, `buffer_table_depth_compare=bind/null`. Nomes e modos exatos; regras na seção "L4, onda 1". |
| `EDEN_POLICY=contained_images=keep` | Volta ao comportamento exato de `docs/gpu-contract-inventory.md` 7.10.18. O padrão `discard` é uma **mitigação declarada**: ao criar um alvo de render por um clear que o cobre, as imagens com a faixa de memória do jogo inteira dentro dele são apagadas sem download; os bytes delas que o alvo novo não cobre não voltam para a memória do jogo. Leitura desses bytes pelos caches da GPU ou como comando gera `LOG_ERROR` (`[ContainedImages]`), com ou sem `EDEN_BACK_THREAD_STATS`. Sem apelido. |
| `EDEN_POLICY=native_gpu_time=legacy-ticks` | Volta ao relógio de antes de `docs/ocarina-walk-design.md` 9.1 (P-1): o timestamp dos reports é o tick de GPU dividido por 1, 256 ou 512 (`GPU Clocks`) para todo título. O padrão `nanoseconds` muda isso só numa sessão que já inicializou um canal nativo (Switch 2): o timestamp é o relógio em nanossegundos, com o tempo desde o último quadro apresentado dividido por 1, 4 ou 16; depois do primeiro canal nativo vale para todo report da GPU (regra de sessão). Padrão novo, A/B devido antes do `main`. Linha `GPU timestamp:` no primeiro canal nativo. Sem apelido. |
| `EDEN_POLICY=buffer_table_depth_on_color=bind` | Experimento de `docs/native-shader-gaps.md` S13.47: num descritor de comparação de profundidade de uma tabela de texturas em buffer, um registro cuja view tem aspecto **de cor** (formato não inteiro, com handle do tipo) é ligado como está, como faz o Fritchii `fritchii-v5.8.4`; no padrão `null` ele amostra a view nula (regra do S13b). **Mitigação declarada:** amostrar com comparação um formato sem esse recurso é indefinido pelo Vulkan (VUID 06479); a validação, se ligada, reclama. Stencil puro e formato inteiro continuam nulos nos dois modos. Contador `bound colour under depth compare` na linha `Back thread tables and ranges`. Sem apelido. |
| `EDEN_POLICY=barrier_noop_fallback=off` | Volta à recusa de antes de `docs/native-shader-gaps.md` S15.22 (B2b). No padrão `on`, um programa nativo que o modelo de tokens de reconvergência recusa numa barreira ("native barrier cancellation exit path" ou "native barrier cancellation mode") ou num `EXIT` incondicional com escopo aberto ("native unclosed reconvergence scope", desde S15.33) é baixado de novo com `BSSY`, `BSYNC` e `BREAK` como no-ops, como faz o Eglantine `origin/nx2` `6be10b5c1`; programa que o primeiro modo aceita não muda. **Mitigação declarada:** a reconvergência das lanes nesses programas não é provada (o `MEMBAR` do `WARPSYNC` dá ordem de memória, não espera de lanes). Linha por programa `lowered in the barrier no-op mode` no log. **O cache de shaders em disco não distingue os modos: tire-o do lugar ao trocar o modo** (um pipeline baixado em `on` continua no cache em `off`). Sem apelido. |
| `EDEN_POLICY=texture_handle_float_arm=refuse` | Volta à recusa de antes de `docs/native-shader-gaps.md` S15.21 e S15.25 (B3). No padrão `accept`, um handle de textura em buffer que chega por um `Phi` com um braço que não é handle e cuja aresta a prova de alcance não exclui é resolvido para o handle dos outros braços, quando o braço é resultado de `FPAdd32`, `FPMul32`, `FPFma32` ou de uma amostra com comparação de profundidade (`BindlessImageSampleDrefImplicitLod`); outro produtor continua recusando. **Mitigação declarada:** se essa aresta executar, a amostra usa o handle dos outros braços em vez do que os bits do braço designariam, mesmo que sejam um handle válido. Contador `float arms accepted without an exclusion proof` na linha `[BufferTexture]` e no texto de recusa. **O cache de shaders em disco não distingue os modos: tire-o do lugar ao trocar o modo.** Só o Vulkan aplica a política. Sem apelido. |
| `EDEN_POLICY=native_table_pointers=off`, `=direct` | `off` volta ao comportamento de antes de `docs/gpu-contract-inventory.md` 7.9.42 (M17, fase 1), para bissecção e para o braço antigo do A/B. `direct` (desde 7.9.46) liga só a fase 1, para bissecção e para o braço antigo do A/B da fase 2. **No padrão `bind` entra também a fase 2 (7.9.46), só em programas nativos de compute:** os 16 slots de cada array de ponteiros lido num deslocamento calculado do cbuf (sem pergunta de mapeamento) e as entradas das tabelas cujo holder está atrás de `phi`, `select` ou de um desses slots, todos no orçamento de buffers de storage do estágio (compute: o limite do cache de buffers, 32 até a etapa B); o que não couber fica de fora, contado em `storage_candidates_dropped`, e as folhas de ponteiro dinâmico sem descritor em `undeclared_dynamic_pointer_leaves`, os dois no aviso `Storage buffer failed to track ...` do pipeline. No padrão `bind` (novo, A/B devido antes do `main`), um acesso global de programa nativo por um ponteiro **carregado da memória para onde um ponteiro de cbuf aponta** (tabela de ponteiros: `LoadGlobal64` de `cb[i][o] + k`, `k` imediato, ≥ 0, múltiplo de 8) liga a entrada da tabela como buffer de storage (`indirect_offset = k`) junto com o holder, e o acesso fica global com escolha do buffer em execução; em `off` esse acesso fica sem buffer e lê zero, como antes. Holder atrás de `phi`, `select` ou array em deslocamento calculado fica sem buffer em `off` e `direct`, e em gráficos também em `bind`. Lida na tradução; **o cache de shaders em disco não distingue os modos: tire-o do lugar ao trocar o modo.** No OpenGL só vale com o backend SPIR-V (GLSL e GLASM recusam a forma e não a recebem). Nulos da ligação contados na linha `Native storage bindings` (`table holder null`, `table entry unmapped`, `table entry null`). Sem apelido. |
| `EDEN_POLICY=native_form_bits=refuse` | Recusa exata da conferência de forma do lowering nativo (`docs/native-shader-gaps.md` S16.13 e S16.14, corrida E): instrução com bit que a linha ISA do opcode não explica ("native bit N not known for <linha>"), ou com bit ou campo fora da forma declarada ("native bit N not modelled by <forma>", "native field at N not canonical for <forma>"), é recusada, e o erro do programa acrescenta `(policy native_form_bits=refuse; ...)`. **Padrão `warn`, mitigação declarada:** a instrução é baixada como antes da conferência existir (a família roda como se ela tivesse passado; nada que a corrida E acrescentou muda as palavras baixadas) e o log dá um WARNING por programa, com orçamento por partida (as 8 primeiras, depois potências de 2): `ampere frontend: key=<chave> at <endereço> stage <n> lowers <k> instructions the form check flags as their form (policy native_form_bits=warn; programs with such instructions in this game: <contador>): instruction <offset> opcode <op> [<4 palavras>]: <motivo>; ...` (até 4 notas por programa, depois `and N more`). Relaxa, para todo jogo, a exatidão da tradução: uma instrução com um bit que o lowering não modela é traduzida como a forma que ele conhece, o que pode dar imagem errada naquele shader em vez de um draw a menos. Motivo do padrão: o zip de prova não tem programa nativo do FE nem do Pokopia (S16.9 M11), e duas formas reais do FE já precisaram de bits a mais. **Destino:** o padrão passa a `refuse` quando os quatro jogos de referência rodarem sem nenhum desses avisos. **O cache de shaders em disco não distingue os modos: tire-o do lugar ao trocar o modo.** Sem apelido. |
| `EDEN_POLICY=alias_copy_upload=upload` | Chave de bissecção de `docs/native-shader-gaps.md` S16.37: volta ao comportamento de antes de `0cd4d43c` (P-2a, `docs/ocarina-walk-design.md` 39 e 43): a imagem que `JoinImages` cria recebe sempre o envio da memória do jogo, mesmo quando uma cópia de alias a escreve inteira. No padrão `skip` (o de hoje, desde `a7d8fd81`; padrão novo, A/B devido antes do `main`) esse envio é pulado. O clear que cobre a imagem continua pulando o envio nos dois modos. Lida uma vez, na construção do cache de texturas. Na linha D1 (`Upload skipped, a whole alias copy covers it`) o contador de pulos fica em zero com `upload`, e os envios com cópia de alias inteira voltam a contar em `with an alias copy that writes the whole image`. Sem apelido. |
| `EDEN_POLICY=front_instance_loop=off` | Chave de bissecção de `docs/native-shader-gaps.md` S16.37: volta ao comportamento de antes de `84c9e69c` (C-2, `docs/ocarina-walk-design.md` 38 e 42): com o split da GPU e as macros na frente, a frente manda à trás todas as escritas, inclusive `draw.end` dentro do laço de instâncias e `vertex_buffer.first`/`count` com o valor que o registrador já tem. No padrão `on` (o de hoje; padrão novo, A/B devido antes do `main`) essas escritas não são mandadas. Lida pela thread da frente quando ela cria o seu estado (início do split), nunca por método. Na linha D4, `not sent by the front` fica em zero com `off`. Sem apelido. |
| `EDEN_POLICY=buffer_table_depth_compare=null` | Chave de bissecção de `docs/native-shader-gaps.md` S16.37: num descritor de comparação de profundidade de uma tabela de texturas em buffer, todo registro que seria ligado (a view que o índice resolve, ou a de cor com `buffer_table_depth_on_color=bind`) passa a amostrar a **view nula**, que é o que a referência acaba fazendo nos 76 fragmentos da tabela de `CB0+0x520` (S16.32). Registro nulo pelo motivo próprio (S13.47) continua com o motivo dele; descritor de cor não muda. No padrão `bind` (o de hoje) nada muda. Lida uma vez por pipeline do Vulkan, na criação, nunca por draw. Contador `depth compare off by policy (S16.37)` na linha `Back thread tables and ranges`, e um aviso por combinação como os de S13.47. Não muda a tradução: o cache de shaders em disco serve aos dois modos. Sem apelido. |
| `EDEN_DIRTY_GRAIN=4/64` | Apelido do grão (padrão `grain-4`, mitigação; `64` seleciona `legacy-64`, com defeito conhecido). Outro valor, inclusive vazio, é erro. |
| `EDEN_HELD_WRITE_MERGE=0/1` | Apelido da junção das escritas seguradas do jogo antes de aplicá-las aos caches (ligada por padrão: regiões contíguas ou sobrepostas na mesma página de 4 KB viram uma; na praça, ~400 regiões por lote viram ~38). Só `0`/`1`; outro valor presente é erro. |

### Comportamento fora da L4 (ainda `getenv` direto)

| Variável | Efeito |
| --- | --- |
| `EDEN_GPU_SPLIT=0/1/2` | GPU emulada em uma thread (0), métodos na thread de trás (1) ou também macros na da frente (2, padrão). |
| `EDEN_FLUSH_DRAWS=N` | Período de envio do trabalho à GPU real, em draws (32 a 1048576, múltiplo de 32). **Padrão: 128 nos títulos do Switch 2** (desktop; de 226162edf do PokeDinner), ~4128 nos outros. Encurta o `Finish` por frame do FE (760 → 255 µs). `4096` volta ao período antigo. |
| `EDEN_GPU_HIGH_PARTS=máscara` | Liga partes do nível High com a precisão em Fast (decimal ou `0x`): 1 releitura de parâmetros de macro, 2 flush de texturas escritas pela GPU, 4 flush antes de invalidar, 8 ordem dos payloads de semáforo (`video_core/accuracy_parts.h`). |
| `EDEN_NX2_MACRO_REFRESH=1` | Releitura de parâmetros de macro nos canais do Switch 2 em qualquer nível; conserta o terreno do Bananza, desligada por padrão (custo no FE não medido; tira as macros da frente). |
| `EDEN_NX2_RESETFIX=0` | Desliga o reset dos registros indiretos feito na CPU no lugar do programa reconhecido pela chave (terreno do Bananza; `vk_rasterizer.cpp`, `TryNx2IndirectReset`). Ligado por padrão. É o candidato a handler da L5 (`architecture-plan.md` 5.1, passo 4). |
| `EDEN_NX2_AV1_DECODER=gav1\|ffmpeg` | Experimento O1g: escolhe o backend AV1 na abertura; padrão gav1, ffmpeg usa dav1d/Cpu ou hardware/Gpu. Loga configuração efetiva e fallback de abertura; erro posterior segue decode_error. Remover depois do A/B decidir o backend. |
| `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1` | Depois do fim de um vídeo, a liberação de imagem do decodificador completa na hora (`native_video_decoder.cpp`). Desligado por padrão. |
| `EDEN_MME_JIT=0` | Macros nativas no interpretador em vez do código compilado. |
| `EDEN_NATIVE_FRONTEND=lower/ampere/auto/compare` | Frontend de shaders nativos (padrão `lower`). **Antes de usar `ampere`, `auto` ou `compare`, tire o cache de shaders em disco do jogo do lugar:** um cache gravado antes de `5be8dd5` guarda os alvos de `BRX` deslocados, que só o frontend direto lê, e o sal não subiu (`native-shader-gaps.md` S15.27, S15.29). O padrão `lower` não usa esses alvos. |
| `EDEN_NO_HEAP_REUSE=1` | Desliga o reaproveitamento de bancos de texturas e dos descritores (para isolar textura errada). |
| `EDEN_WINDOW_TITLE` | Título da janela no vibeden-cli (usado internamente pelo próprio frontend). |

### Experimentos (desligados; cada um com destino)

| Variável | Efeito |
| --- | --- |
| `EDEN_INLINE_DEFER=1/2` | Desligado; não ganhou no saldo (`back-thread-split-plan.md` 3.20). Um upload inline sem dados da GPU na região adia para o próximo `FlushCaching` a invalidação dos caches de buffer e shader (`1`, seguro) ou também a de texturas (`2`, como no PokeDinner, com risco documentado). Destino a decidir. |
| `EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=N`, `EDEN_NATIVE_SSBO_SYNC_WINDOW_MIB=N` | Janelas do binding de storage por ponteiro nativo (`gpu-contract-inventory.md` 7.9.20; exceção de `AGENTS.md` 4.1 em 7.9.22). **Padrão sem chave: 8 MiB nas duas**, mitigação declarada (usuário, 2026-11-10): o binding continua ligado até o alcance do 7.9.2, mas só a janela a partir do ponteiro é marcada como escrita pela GPU (`MARK`) e sincronizada a cada uso (`SYNC`; o resto, uma vez por quadro). `N` de 1 a 4095 muda a janela; **`0` desliga** e volta ao 7.9.2 exato (é o braço do A/B). Valor inválido lança `std::invalid_argument` na criação do renderizador. **O que a janela relaxa (por inteiro em 7.9.22):** além dela, a gravação da GPU fica só no buffer do host, nunca chega à memória do jogo e é apagada quando a página sobe de novo; e o dado da CPU chega ao shader com atraso até a próxima apresentação (sem apresentação, sem limite). Com `EDEN_BACK_THREAD_STATS`, a linha `Native storage windows`. **Destino:** virar política da L4, ou sair quando o alcance provado ou observado do programa entrar (7.9.18). |

### Diagnóstico (desligado por padrão)

| Variável | Efeito |
| --- | --- |
| `EDEN_BACK_THREAD_STATS=1/2` | Loga a cada 4 s onde a thread de trás gasta o tempo (trechos do `PrepareDraw`, descritores, esperas no scheduler, worker do Vulkan, locks dos caches, frente do split) e grava o CSV de quadros (FrameStats). `2` serializa os carimbos (`lfence`) e, desde o CQ2 (`gpu-contract-inventory.md` 7.9.37, 7.9-D24), confere os memos de binding: cada acerto (binding de storage nativo, resolução de storage e binding de uniform) é recalculado e comparado, o resultado calculado vale, e as diferenças contam em `memo mismatches so far` na linha `Native storage bindings` (a primeira de cada memo vai ao log como `binding memo mismatch`). Com `2` o memo não economiza nada: é para conferir, não para medir. Custa ~1-2%: usar nos dois braços de um A/B (`AGENTS.md` 7). |
| `EDEN_QUERY_SEGMENT_VALUES=0/1` | Diagnóstico 7.5: desligado por padrão; confere o absoluto CPU contra o snapshot da redução GPU em cada checkpoint. Retém até oito downloads, acrescenta cópia e invalidação, loga valores/época/precisão; não usar para medir custo. Nos drivers CPU-only registra só CPU, sem alegar validação GPU. Remover depois do A/B do 7.5. |
| `EDEN_TEXTURE_TABLE_STATS=1` | Loga a cada 4 s as estatísticas das tabelas de texturas e dos bancos. |
| `EDEN_LIST_DIAG=pop,blk[,blkcmp]` | Coerência das escritas seguradas (`list-diag-design.md`, seção 12). Ajustes: `EDEN_LIST_DIAG_SAMPLE` (1 em N páginas, padrão 8), `EDEN_LIST_DIAG_SEED`, e para o `blkcmp` `EDEN_LIST_DIAG_BLKCMP_SEED`, `_ODDS` (padrão 4), `_BUDGET` (5/s), `_BURST`, `_MAXBYTES` (4096). O `blkcmp` faz `Finish` e zera as queries de oclusão. |
| `EDEN_LIST_DIAG=cmd` | A3/A4 opt-in explícito (combinável com `pop,blk`; fora de `=1` e `list`). Referência histórica privada de command list no dono Vulkan/nativo; fonte executada intacta. 64 KiB, 1 amostra/s, burst 2, uma em voo incluindo quarentena, 250 ms cooperativos; ledger 1024/canais 128. Faz submit/cópia/espera e perturba oclusão (7.5). Nunca comprova ausência de A/M/G nem causalidade visual; rotas NI fora da cópia direta do ring indisponíveis. Ferramenta permanece enquanto a 4.2 estiver aberta; uso corretivo exige desenho próprio. Detalhe: `gpu-produced-data-plan.md` 13.13/13.15/13.16. |

### Removidas

| Variável | Quando e por quê |
| --- | --- |
| `EDEN_CPU_WRITE_PAGES=N` | 2026-11-09, mecânica: experimento rejeitado (o jogo "parece 10 FPS", `back-thread-split-plan.md` 3.13); o padrão (N = 1) é o código que ficou. A estatística "held on one of the core's last 16 held pages" continua sob `EDEN_BACK_THREAD_STATS`. |
| `EDEN_NATIVE_SKIP_HASH=<hex>,...` | 2026-11-09, mecânica: diagnóstico O1h com destino "apagar quando o S7 fechar"; o S7 fechou quanto à causa (teto de 8 MiB, `ocarina-plan.md` O0.13.10). Não era observada pela L4. |

### Só nos testes (não mudam o emulador)

`src/tests/video_core/native_shader.cpp` lê `EDEN_NATIVE_SHADER_FIXTURES` (pasta de fixtures; sem ela os casos que dependem de
fixture não rodam) e `EDEN_NATIVE_ARITHMETIC_REPORT` (caminho de um relatório a gravar). O caso `[.native-shader-captured]` mora
em `native_shader_captured.cpp` desde 2026-11-12 (Smell-D12) e lê a mesma `EDEN_NATIVE_SHADER_FIXTURES`,
`EDEN_NATIVE_DESCRIPTOR_REPORT` e `EDEN_NATIVE_SPIRV_CHECK`; `EDEN_NATIVE_INFO_REPORT` (desde `0f684e59`) acrescenta a um arquivo uma linha por programa traduzido com as contagens de tradução dos caminhos silenciosos (`native-shader-gaps.md` S16.18); nele, `EDEN_NATIVE_SHADER_CS` filtra os `*_cs.ash` da pasta pelo nome (só os que contêm o texto), `EDEN_NATIVE_SPIRV_OUT` grava ali cada módulo emitido como `<nome>.spv` e `EDEN_NATIVE_IR_DUMP` grava o IR traduzido como `<nome>.ir` (desde `gpu-contract-inventory.md` 7.9.46, ponto 9); nos três casos de dumps, `EDEN_NATIVE_COMPUTE_STORAGE_BUFFERS=<n>` (1 a 128) troca o limite de buffers de storage de compute que as réplicas do host copiam do cache de pipelines (32 até a etapa B de 7.9.46) para traduzir com o limite da etapa B (128); outro valor derruba o caso; só teste; no caso dos dumps de task e mesh (S15-D24, desde 2026-11-13), `EDEN_NATIVE_SHADER_MS` filtra os `*_ms.ash`/`*_ts.ash` pelo nome e `EDEN_NATIVE_IR_DUMP` grava o IR traduzido de cada um como `<nome>.ir` numa pasta (desde `7bf28ea`; só teste, nunca o emulador); no caso dos dumps de fragmento, vértice e geometria (`native-shader-gaps.md` S16.19, desde 2026-11-13), `EDEN_NATIVE_SHADER_GFX` filtra os `*_fs.ash`/`*_vs.ash`/`*_gs.ash` pelo nome, e `EDEN_NATIVE_IR_DUMP`, `EDEN_NATIVE_INFO_REPORT`, `EDEN_NATIVE_SPIRV_CHECK` e `EDEN_NATIVE_SPIRV_OUT` valem como nos outros dois. Nos três casos de dumps (`native-shader-gaps.md` S16.33, desde 2026-11-13), `EDEN_NATIVE_HOST_FACTS=<arquivo>` troca o host e o perfil escritos à mão (uma placa NVIDIA) pelos montados de um arquivo de fatos de uma máquina real (`docs/reference/host-*/host-facts.txt`, de `tools/host-profile`), com a réplica do mapeamento do construtor do `PipelineCache`; com ele, o caso de task e mesh aplica também as recusas de pipeline do dispositivo (`MeshDraw`), e um fato que falta ou está `missing` derruba o caso dizendo a chave; sem a variável, nada muda; só teste. Um caso oculto à parte, `[.host-facts]`, confere a réplica sobre os dois arquivos. Os harnesses usam nomes sem o prefixo `EDEN_` (`LIST_DIAG_FORCE_MUTANT`, `POLICY_EXPECT_*`,
`NATIVE_HMMA_SPIRV_OUT`, `NATIVE_IPA_SPIRV_OUT`), descritos no `run.sh` ou no README de cada um.

## L4, onda 1

A precedência é padrão < apelido válido < `EDEN_POLICY` válido. Cada entrada é uma transação:
qualquer erro em `EDEN_POLICY` descarta todos os seus itens, preservando os padrões e aliases válidos.
Um alias inválido não desfaz o outro. Erros aparecem em ERROR, com o valor recebido e o aceito;
sobreposição de alias válido divergente aparece em WARNING, concordância em INFO. Erro de alias
continua visível quando `EDEN_POLICY` seleciona um valor válido para o mesmo campo.

Exemplos: `EDEN_POLICY=held_write_grain=legacy-64` equivale ao alias `EDEN_DIRTY_GRAIN=64`;
`EDEN_POLICY=held_write_merge=off` equivale a `EDEN_HELD_WRITE_MERGE=0`.
`EDEN_POLICY=held_write_grain=grain-4,held_write_merge=off` seleciona ambos.
`contained_images` (7.10.18) entrou depois da onda 1, com as mesmas regras e sem apelido: `EDEN_POLICY=contained_images=keep`.
`native_gpu_time` (`docs/ocarina-walk-design.md` 9.1) também, sem apelido: `EDEN_POLICY=native_gpu_time=legacy-ticks`.
`buffer_table_depth_on_color` (`docs/native-shader-gaps.md` S13.47) também, sem apelido: `EDEN_POLICY=buffer_table_depth_on_color=bind`.
`barrier_noop_fallback` (`docs/native-shader-gaps.md` S15.22) também, sem apelido: `EDEN_POLICY=barrier_noop_fallback=off`.
`texture_handle_float_arm` (`docs/native-shader-gaps.md` S15.21) também, sem apelido: `EDEN_POLICY=texture_handle_float_arm=refuse`.
`native_table_pointers` (`docs/gpu-contract-inventory.md` 7.9.42) também, sem apelido: `EDEN_POLICY=native_table_pointers=off` ou `=direct`.
`native_form_bits` (`docs/native-shader-gaps.md` S16.14) também, sem apelido: `EDEN_POLICY=native_form_bits=refuse`.
`alias_copy_upload` (`docs/native-shader-gaps.md` S16.37) também, sem apelido: `EDEN_POLICY=alias_copy_upload=upload`.
`front_instance_loop` (`docs/native-shader-gaps.md` S16.37) também, sem apelido: `EDEN_POLICY=front_instance_loop=off`.
`buffer_table_depth_compare` (`docs/native-shader-gaps.md` S16.37) também, sem apelido: `EDEN_POLICY=buffer_table_depth_compare=null`.
Não há preset selecionável; split, High, Settings e as demais chaves continuam fora do registro.

**D1:** o alias de merge agora aceita exatamente `0` e `1`. Textos que começam com `0` mas não
são exatamente `0` (`00`, `0abc`, `0 `, `0x0` etc.) antes desligavam a junção; agora são erro e,
sem override válido, deixam o padrão on. Outros textos inválidos, inclusive vazio, já resultavam
em on e agora também geram erro. Os padrões e entradas válidas não mudaram.

**D2:** o primeiro acesso a qualquer política congela as duas juntas por processo. Alterações
programáticas do ambiente entre os dois primeiros usos antigos não são reconfiguração suportada.
O perfil deve estar definido antes de iniciar o processo, como o `vibeden.ps1` já faz.

Cada partida reanuncia o mesmo snapshot em `[Policy]`; a linha antiga do grão e o relatório
periódico continuam. `observed` mostra valores brutos atuais de chaves conhecidas fora do registro
(`raw values, effect not interpreted; not owned by registry`), sem interpretar efeitos nem provar
valores cacheados. Settings são uma seleção no início, não um resumo permanente de toda a GPU.
O `EDEN_CPU_WRITE_PAGES` (experimento rejeitado) saiu do código em 2026-11-09; continua em `kObservedNames` para que a
linha `observed` diga `(removed rejected experiment; no effect)` a quem ainda o defina, em vez de ignorá-lo em silêncio.

Os aliases saem quando todos os perfis locais usarem `EDEN_POLICY` e os scripts do planejador deixarem
de depender da linha antiga. Até lá, o anúncio recomenda a forma `EDEN_POLICY` equivalente.
Perfis de validação e A/B: `l4-policy-design.md` 5.10 e resultado em 5.15. Copiar o novo
`tools/windows/vibeden.ps1` para `E:\GitRepos\vibeden-tools` para guardar todas as linhas `[Policy]`
com timestamps, na ordem, no `.info`; o log continua sendo a referência.
