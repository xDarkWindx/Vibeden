# Registro de `architecture-plan.md`

Seções movidas de `docs/architecture-plan.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/architecture-plan.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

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


<!-- moved from docs/architecture-plan.md -->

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


<!-- moved from docs/architecture-plan.md -->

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


<!-- moved from docs/architecture-plan.md -->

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


<!-- moved from docs/architecture-plan.md -->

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


<!-- moved from docs/architecture-plan.md -->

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


<!-- moved from docs/architecture-plan.md -->

### 12.14 Leitura do parecer 12.13 (planejador, 2026-11-14; sobre `fc573c7`)

R1 `aprovado`. Retificação do relato 12.12, que 12.13 aponta: `build_identity_tests.sh` **não para** no primeiro build
falho; acumula a falha em `build_failed` e segue até o fim, e a saída final é 1. O requisito de R1-B3 (a suíte não passa
com build falho) está cumprido assim; a frase "para antes" de 12.12 deve ser lida como "recusa a suíte". Sem mudança
de código.


<!-- moved from docs/architecture-plan.md -->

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

#### 12.6.12 A branch rebaseada sobre o `dev` `b5ebb5b7`: correspondência de SHAs (planejador, 2026-11-14; era 12.6.11 nesta branch até `df76cfc1`: o número 12.6.11 é do parecer do revisor, que está no `dev` `c6fb0b19`)

O usuário passou o `dev` ao revisor e a outro planejador; esta linha segue na branch `refactor-lowering`, que foi rebaseada
sobre o `dev` `b5ebb5b7` (que já tem a fase 2 de M17 e a ordem das escritas de compute, `native-shader-gaps.md` S16.44). Os
relatos 12.6.1 a 12.6.10 citam os SHAs de antes; valem os de depois: `a4a82e49` → `af37653e`, `6cf77d5f` → `b9cb2e68`, `6e0820c3` → `462194a9`, `c3c77c7f` → `8e02f4ae`, `bcb6863c` → `845327aa`, `440e7035` → `48025893`, `bb8a6c7a` → `1c9c581a`, `bfe98c22` → `55150450`, `39afbb30` → `9c59503c`, `4d2b2304` → `f06b9811`, `a301ba63` → `86272939`, `224b1b64` → `31808bbb`, `8c037463` → `ea4095f0`, `9ade269c` → `5a0dfa63`, `74f569f6` → `36031760`, `fde6ee85` → `546ea476`, `f161b9f8` → `f25b1f39`, `e47351f5` → `451da62b`, `cae94d84` → `77a86b27`, `f1df98a5` → `ff62decd`, `c52238e9` → `d6b7e176`, `9bccc548` → `47b8f03e`, `91818e88` → `92b8f3e3`, `244a7992` → `634f457c`, `dcac0847` → `2e064834`, `b359ce8d` → `e1c90fe8`, `4c155bd7` → `77553476`, `4b2f6a88` → `c71045ef`. Um conflito só no rebase, em
`docs/handoff-coder.md` (ficaram as linhas dos dois lados). **Conferido na árvore rebaseada (rodado pelo planejador):**
`msvc-check` sobre `b5ebb5b7`, 62 arquivos, 62 conferidos, 0 achados; `code_index --check` 0 problemas;
`policy-harness/run.sh` verde; `fingerprint.sh check` OK (digest `1c938d85`, revisão 7, cache do Vulkan 46). O estado desta
linha daqui em diante: `docs/handoff-branch.md`.

### 14.3 Parecer do desenho do Lote A sobre `394831d` (revisor, 2026-11-19)

**Veredito:** bloqueado. [B]: A4-B1, A3-B2, A6-B3. A1, A2, A5 aprovados.

- **[B] A4-B1:** o construtor chama `Emplace(VariantKey{})` com `variants` vazio (`vk_texture_cache.cpp:3232-3233`); `variants.front()` ali é UB (5.2). Fecha quando: com `variants` vazio só `spare_sampler` serve (nulo: relança) e o helper puro cobre "vazio" com e sem `spare`.
- **[B] A3-B2:** `ReleaseIdleBuffers` e `CreateBufferOverBudget` sem thread. `Request` e `FreeDeferred` usam `DRAW_SIDE_BACK_ONLY(Staging, ...)` e `guard.Lock()` (`vk_staging_buffer_pool.cpp:106-108,120-122`); `CreateBuffer` usa `DRAW_SIDE_BACK_ONLY(Allocator, ...)` (`vulkan_memory_allocator.cpp:350,407`). O `Buffer` nasce no helper: sem portão, o `erase` corre contra `Request`. Fecha quando: o desenho exige os dois portões e o `guard.Lock()`.
- **[B] A6-B3:** o `new_handler` não diz o que faz ao desistir (5 s); retorno sem liberar memória vira laço infinito no `operator new`; o estado de `NewHandlerWindow` é compartilhado entre threads. Fecha quando: o desenho fixa uma saída (lançar `std::bad_alloc` ou `set_new_handler(nullptr)`), a proteção do estado sem alocação, e o teste "desiste em 5 s sem pedir nova tentativa".

- **[D] A2-D1:** testar `buffer->Handle()` (`vk_rasterizer.cpp:2446`); a saída precisa de `note_outcome` (`:2397`).
- **[D] A3-D2:** `CreateBuffer` já loga `LOG_CRITICAL` antes de lançar (`vulkan_memory_allocator.cpp:371`): o passo (a) imprime CRITICAL falso. Alternativa: nível de log por parâmetro.
- **[D] A4-D3:** `Variant::Get()` põe um ramo em `Handle()`/`Find()`, por draw, sem medida. Alternativa: campo `handle` resolvido no `Emplace`. `held` da borda custom (`:3260`) vaza ao emprestar.
- **[D] A6-D4:** a espera roda no VEH e sob locks; logar o estouro fora dele.
- **Fora do diff:** `TryPopGeneralChannel` é LIFO (`core.cpp:1036`), [D]. Chamadores só HLE: A1.2 seguro.

**Rodou:** só leitura. **Não rodou:** harness, mutantes, `msvc-check` (sem diff).

### 14.5 Parecer do delta de A4-B1, A3-B2 e A6-B3 sobre `b0fece5` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. O desenho do Lote A (A1–A6) pode ir ao codador.

- **[D] A3-D3:** `CreateAlignedBuffer` chamado de `CreateBuffer` (já sob `DRAW_SIDE_BACK_ONLY(Allocator, ...)`) repete o portão: inofensivo na back, mas o `CreateBuffer(ci, usage, min_alignment)` com alinhamento ≤1 (`vulkan_memory_allocator.cpp:409`) deve continuar delegando sem o novo caminho. Alternativa: portão só nas entradas públicas.
- **[D] A6-D5:** com `thread_local` cada thread tem a própria janela de 5 s: N threads em OOM esperam em paralelo, sem teto global. Aceitável (a espera é só em erro de commit); o relato do codador diz isso.
- **Fora do diff:** nada.

Conferido: A4-B1 (vazio só com `spare`, nulo relança, casos com e sem `spare` e `handle` resolvido no `Emplace` sem ramo por draw, devolução do orçamento de borda); A3-B2 (portões `Staging` com `guard.Lock()` e `Allocator`, mesmo contrato de `Request`); A6-B3 (`thread_local`, `GiveUp` lança `std::bad_alloc`, teste de `GiveUp` aos 5 s). **Rodou:** só leitura. **Não rodou:** harness, mutantes, `msvc-check` (sem diff).


<!-- moved from docs/architecture-plan.md -->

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

