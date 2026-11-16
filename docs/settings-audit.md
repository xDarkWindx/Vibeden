# Auditoria das opções do menu

O que cada opção do menu (e do `qt-config.ini`) muda **na nossa árvore**, no caminho que o usuário roda: Windows,
Vulkan, NVIDIA, com a divisão da GPU em frente e trás. Pedido do usuário (2026-11-11 e 2026-11-16). Feita sobre o
`dev` `4198f8c0`; os números de linha da seção 6 valem para esse commit. As chaves `EDEN_*` e as políticas ficam em
`env-switches.md`; as configurações arquivadas do usuário, em `config/README.md`.

**Como foi feita:** levantamento por subagente (script que lista, para cada membro de `Settings::Values`, os usos
fora da interface, do Android e dos testes, mais leitura do leitor de cada opção). 171 opções cobertas em 105
linhas; `Controls`, interface e caminhos ficaram de fora. **Conferido pelo planejador no código:** os níveis de
`gpu_accuracy` e a parada da divisão em `High` (`gpu_split.cpp` `MaybeStart`), `MustFlushRegion` do Vulkan,
`use_reactive_flushing` em `memory.cpp`, o laço de `vk_turbo_mode.cpp`, o portão dos `cpuopt_*` em
`arm_dynarmic_64.cpp`, `skip_cpu_inner_invalidation` e `sync_memory_operations`. O resto da tabela é relato do
subagente, com o grau que ele deu por linha. **Grau:** verificado (o leitor foi lido), medido (com a fonte) ou
hipótese.

| Item | Estado |
| --- | --- |
| tabela opção por opção | `entregue` (6) |
| opções mortas e anuladas | `entregue` (3, 4) |
| testes sem build | `aberto`: esperam o usuário (2) |
| configuração de referência das rodadas | `em desenho`: proposta em 5, falta o usuário aceitar |
| `perf_report.py` vigiando as opções de 5 | `aberto` (5) |

## 1. As opções do usuário que não estão no padrão (partida `055831`, 2026-11-16)

| Opção | Valor | O que faz aqui | Recomendação | Grau |
| --- | --- | --- | --- | --- |
| `gpu_accuracy` | `Low` | Só existem `Low` e `High`. `High` **desliga a divisão da GPU**, lê command lists com flush e atrasa fences. `Low` é o único nível em que tudo o que medimos vale. | manter | verificado |
| `force_max_clock` | ligado | Uma thread (`TurboMode`) com um segundo dispositivo Vulkan despacha compute em laço enquanto houve submit nos últimos 100 ms, para a placa não baixar o clock. | **testar desligado**: custa 16% de um núcleo (medido no perfil, `draw-path-plan.md` 17 no registro) numa máquina com 6,1 de 8 núcleos ocupados; se ajuda as esperas da placa é hipótese | verificado; efeito: hipótese |
| `use_asynchronous_shaders` | ligado | O draw cujo pipeline ainda compila é pulado; liga as threads de compilação. | manter para jogar; medir sempre com o cache de shaders quente | verificado |
| `async_presentation` | ligado | A apresentação roda em thread própria. | manter (um valor fixo nas medidas) | verificado; efeito: hipótese |
| `use_vsync` | `Immediate` | Só o modo de apresentação do swapchain; o limite de FPS vem de `use_speed_limit`. | manter: o FPS medido não fica preso à tela | verificado |
| `vram_usage_mode` | `Aggressive` | Sobe o teto de memória de vídeo que o coletor de texturas usa: menos texturas apagadas e recriadas. | manter com 16 GB | verificado; efeito em FPS: hipótese |
| `astc_recompression` | `Bc3` | Recomprime ASTC em BC3 (um quarto da memória, qualidade menor). Com `accelerate_astc=Gpu` há hoje rota de transcodificação na placa. | manter; só importa em jogo com ASTC | verificado no código; medido só no build antigo (`gpu-contract-inventory.md` 7.10.24) |
| `fast_gpu_time` | `Normal` (por jogo) | Muda o relógio de GPU que o **jogo** lê, não a placa. O padrão é `Boost`. | manter; as rodadas antigas estavam em `Boost`, então não se comparam nesse ponto | verificado |
| `memory_layout_mode` | 12 GB | Memória anunciada ao jogo. | manter (título nativo do Switch 2) | verificado; custo no host: não traçado |
| `scaling_filter`, `anti_aliasing` | `ScaleForce`, `Smaa` | Passes de saída sobre a imagem pronta; não tocam os alvos do jogo. | manter; custo pequeno na placa | verificado; custo: hipótese |
| `use_auto_stub` | ligado | Serviço que falta responde sucesso. | manter, sabendo que esconde falha de serviço (`ocarina-plan.md`) | verificado |

`sync_memory_operations` estava ligado no arquivo de 2026-11-11 e não aparece mais fora do padrão: está desligado.
Ligado, cada lista de comandos com o bit de sincronização drena a trás e espera um fence.

## 2. Testes sem build, na ordem do efeito esperado no Ocarina

| # | Trocar | O que olhar | O que pode quebrar | Grau do efeito |
| --- | --- | --- | --- | --- |
| 1 | `use_reactive_flushing` desligado | FPS na sacada; brilho, grama e folhas | dado da GPU lido velho pela CPU do jogo | hipótese forte: a opção tira a leitura direta de **toda** página em cache, 12,5% da thread principal (medido no perfil; `draw-path-plan.md` 20.2) |
| 2 | `force_max_clock` desligado | FPS; se as esperas da placa mudam | nada conhecido | hipótese |
| 3 | `cpu_accuracy` em `Unsafe` | FPS | conta de ponto flutuante menos exata (física, animação) | hipótese: 64% da thread principal é código do jogo traduzido |
| 4 | modo portátil (`use_docked_mode`) | FPS e nitidez | o jogo pode pedir resolução menor | hipótese; no FE o subagente viu o pedido de resolução mudar, no Ocarina não foi traçado |
| 5 | `use_speed_limit` desligado | só para medir teto | o jogo corre mais rápido | hipótese |

Não vale testar: `gpu_accuracy=High` (desliga a divisão; não é "o mesmo, mais exato").

## 3. Opções mortas no nosso caminho

| Opção | Por quê | Grau |
| --- | --- | --- |
| `skip_cpu_inner_invalidation` | o único leitor é `RasterizerInterface::InnerInvalidation`, que `RasterizerVulkan::InnerInvalidation` substitui sem ler a opção | verificado |
| `frame_gen` e as seis `frame_gen_*` | a geração de quadros só é compilada no Android; `frame_gen=true` no arquivo ainda forçaria `Fifo` | verificado (CMake) |
| `use_optimized_vertex_buffers` | lida só sob `__ANDROID__` | verificado |
| `enable_compute_pipelines` | só desfaz um bloqueio de uma faixa de drivers da Intel | verificado |
| `patch_old_qcom_drivers`, `debug_knobs`, `cpu_backend`, `use_virtual_sd`, `sound_index` | sem leitor no desktop | verificado por busca; `sound_index` não traçado |

## 4. Opções anuladas ou que seguem outra

| Opção | Anulada por | Grau |
| --- | --- | --- |
| os 11 `cpuopt_*` | só valem com `cpu_accuracy=Debugging` | verificado |
| os 7 `cpuopt_unsafe_*` | só valem com `cpu_accuracy=Unsafe`; em `Auto` o código liga sozinho `UnfuseFMA` e `IgnoreGlobalMonitor` | verificado |
| `use_vulkan_driver_pipeline_cache` | política `vk_pipeline_cache=auto`: nos drivers da NVIDIA e da AMD o emulador não cria o próprio cache | verificado |
| `dma_accuracy`, `gpu_fence_behavior` em `Default` | seguem `gpu_accuracy` | verificado |
| `fsr_sharpening_slider` | só com filtro FSR ou SGSR | verificado |
| `cpu_ticks`, `gpu_unswizzle_*_size`, `gpu_log_*` | dependem da opção que as liga (`use_custom_cpu_ticks`, `gpu_unswizzle_enabled`, `gpu_log_level`) | verificado |

## 5. Configuração de referência para as rodadas de medida (proposta)

Fixar, e dizer no relato da rodada o que fugir: `gpu_accuracy=Low`, `dma_accuracy` e `gpu_fence_behavior` em
`Default`, `use_asynchronous_gpu_emulation` e `use_multi_core` ligados, `cpu_accuracy=Auto`,
`sync_memory_operations` desligado, `use_vsync=Immediate`, `use_speed_limit` ligado em 100, `resolution_setup=Res1X`,
modo dock, cache de shaders em disco ligado e quente, e **um valor escolhido** (o mesmo nos dois braços) para
`use_reactive_flushing`, `force_max_clock`, `async_presentation`, `fast_gpu_time`, `memory_layout_mode`,
`vram_usage_mode`, `astc_recompression`, `use_asynchronous_shaders`, filtro e anti-aliasing.

O `perf_report.py` (`WATCHED`) vigia hoje `vram_usage_mode`, `astc_recompression`, `accelerate_astc`,
`force_max_clock`, `use_asynchronous_shaders`, `gpu_accuracy`, `resolution_setup` e `use_disk_shader_cache`, e
lista as outras fora do padrão. Faltam na lista vigiada: `use_reactive_flushing`, `sync_memory_operations`,
`async_presentation`, `use_vsync`, `fast_gpu_time`, `memory_layout_mode`, `dma_accuracy`, `gpu_fence_behavior`,
`use_speed_limit`, `cpu_accuracy`, `use_docked_mode`.

## 6. Tabela por opção (sobre `4198f8c0`; relato do subagente, grau por linha)

Veredito: `ajuda` (velocidade), `atrapalha`, `imagem`, `neutra`, `morta`, `anulada por ...`, `diagnóstico` (muda o
que o log ou a medida mostram). "Lido por" exclui a interface, o Android e os testes.

### Renderer (Renderer, RendererAdvanced, RendererHacks, RendererExtensions, RendererDebug)

| ini key (membro) | padrão | valor do usuário | na UI | lido por | o que faz na nossa árvore | veredito | grau |
|---|---|---|---|---|---|---|---|
| backend (renderer_backend) | Vulkan | Vulkan (backend=1) | sim: API: | video_core/video_core.cpp:CreateRenderer:30; video_core/gpu_split.cpp:MaybeStart:84; video_core/engines/draw_manager.cpp:333 | Escolhe o renderizador; o split da GPU só inicia com Vulkan. OpenGL/null só mudam o que o resto da árvore lê (várias leituras estão em renderer_opengl). | neutra (Vulkan é o único caminho nosso) | verificado |
| vulkan_device | 0 | padrão (0) | sim: Device: | video_core/renderer_vulkan/renderer_vulkan.cpp:118 | Índice da GPU física usada. | neutra | verificado |
| resolution_setup | Res1X | Res1X (padrão) | sim: Resolution: | common/settings.cpp:UpdateRescalingInfo (chamada em video_core/video_core.cpp:60); shader_recompiler/ir_opt/rescaling_pass.cpp:113; video_core/renderer_vulkan/present/layer.cpp:221 | Fator de escala dos alvos de render; >1X muda o código de shader (rescaling pass), o tamanho das imagens e o limite de memória (vram_usage_mode, max_anisotropy Automatic). | imagem (mais nítido) / atrapalha acima de 1X | verificado |
| use_vsync (vsync_mode) | Fifo | Immediate (use_vsync=0) | sim: VSync Mode: | video_core/renderer_vulkan/vk_swapchain.cpp:ChooseSwapPresentMode:50 | Modo de apresentação do swapchain. Com use_speed_limit ligado e modo Standard o modo escolhido vale como está (Immediate = sem espera de vsync, tearing); o teto de FPS vem do Conductor/limite de velocidade, não daqui. Com frame_gen ligado força Fifo. | ajuda (tira a espera do vsync da apresentação); diagnóstico (FPS medido não é limitado pela tela) | verificado |
| scaling_filter | NearestNeighbor | ScaleForce | sim: Window Adapting Filter: | video_core/present.h:9 (seleção do passe de adaptação de janela) | Filtro do passe final que leva a imagem à janela. ScaleForce é um passe extra de shader na GPU (custo pequeno, hipótese). | imagem (suavização) / atrapalha (pouco) | verificado (leitor); custo: hipótese |
| fsr_sharpening_slider | 25 | padrão (25) | sim: FSR Sharpness: | video_core/renderer_vulkan/present/fsr.cpp:179; video_core/renderer_vulkan/present/sgsr.cpp:109 | Só alimenta os filtros FSR e SGSR. Com scaling_filter=ScaleForce não é lido. | anulada por scaling_filter (só vale com Fsr/Sgsr) | verificado |
| aspect_ratio | 16:9 | padrão | sim: Aspect Ratio: | core/frontend/framebuffer_layout.cpp:29 | Layout da janela / barras. | neutra | verificado |
| anti_aliasing | None | Smaa | sim: Anti-Aliasing Method: | video_core/present.h:13 (passe de apresentação) | FXAA/SMAA como passes de saída sobre a imagem já composta, não sobre os alvos do jogo. SMAA = vários passes extras (custo na GPU, hipótese). | imagem / atrapalha (pouco) | verificado (leitor); custo: hipótese |
| post_shader_chain | vazio | padrão (vazio) | só ini (QString) | video_core/post_processing/fx_chain.cpp:129,280 | Cadeia de efeitos ReShade (só se o build tem HAS_RESHADE, ENABLE_RESHADE padrão ON). Vazia = nenhum passe. | neutra (vazia) | verificado |
| post_shader_preset | vazio | padrão | só ini | video_core/post_processing/fx_preset.cpp:239 | Preset de efeitos; vazio = nada. | neutra | verificado |
| post_shader_enabled | true | padrão (true) | sim: Enable post-processing effects | video_core/renderer_vulkan/present/layer.cpp:250 | Liga a cadeia de efeitos; com cadeia vazia não há passe. | neutra | verificado |
| frame_gen | false | padrão | não (ini; UI só no Android) | video_core/renderer_vulkan/vk_swapchain.cpp:51; video_core/renderer_vulkan/vk_blit_screen.cpp:129; video_core/renderer_vulkan/present/frame_gen.cpp:205 (só com HAS_LSFG) | Geração de quadros (LSFG): ENABLE_LSFG só liga no Android (CMakeLists.txt:86). No Windows os arquivos frame_gen não entram no build; as duas leituras fora deles (vk_swapchain, vk_blit_screen) só mudariam o modo de apresentação para Fifo e criariam quadros com storage se alguém pusesse true no ini. | morta (não compilada no Windows; true no ini só atrapalharia) | verificado (CMake); efeito de true: hipótese |
| frame_gen_multiplier | 2 | padrão | não | common/settings.cpp:FrameGenMultiplier (só usada por vk_present_manager.cpp:SetImageCount sob HAS_LSFG) | Multiplicador da geração de quadros. | morta (Android/LSFG) | verificado |
| frame_gen_target_rate | 0 | padrão | não | video_core/renderer_vulkan/present/frame_gen_pacer.cpp:72 (HAS_LSFG) | Taxa alvo da geração de quadros. | morta (Android/LSFG) | verificado |
| frame_gen_flow_scale_auto | true | padrão | não | video_core/renderer_vulkan/present/frame_gen.cpp:31 (HAS_LSFG) | Escala do fluxo óptico. | morta (Android/LSFG) | verificado |
| frame_gen_flow_scale | 75 | padrão | não | video_core/renderer_vulkan/present/frame_gen.cpp:27 (HAS_LSFG) | Escala do fluxo óptico. | morta (Android/LSFG) | verificado |
| frame_gen_queue_target | 0 | padrão | não | video_core/renderer_vulkan/vk_present_manager.cpp:369 (só sob HAS_LSFG) | Fila de composição da geração de quadros. | morta (Android/LSFG) | verificado |
| frame_gen_dump_flow | false | padrão | não | video_core/renderer_vulkan/present/frame_gen.cpp:251 (HAS_LSFG) | Despeja o fluxo óptico. | morta (Android/LSFG) | verificado |
| use_asynchronous_gpu_emulation | true | padrão (true) | só ini (sem rótulo) | video_core/video_core.cpp:64; core/core.cpp:156; video_core/gpu_thread.cpp:PushCommand:175 | true: a CPU empilha comandos na thread da GPU sem esperar. false: PushCommand passa a bloquear o chamador até o comando executar (também muda cpu_manager.SetAsyncGpu). A relação com o split (EDEN_GPU_SPLIT) não foi traçada. | ajuda (true é o padrão; false atrapalha muito) | verificado |
| fullscreen_mode | Borderless | padrão | sim: Fullscreen Mode: | yuzu_cmd/emu_window/emu_window_sdl3.cpp:153; yuzu/main_window.cpp:3224 | Modo de tela cheia; só frontends, nenhum leitor no núcleo. | neutra (só frontend) | verificado |
| bg_red, bg_green, bg_blue (bg_red / bg_green / bg_blue) | 0 | padrão | sim (seletor de cor) | video_core/renderer_vulkan/present/window_adapt_pass.cpp:73-75 | Cor das barras ao redor da imagem. | neutra | verificado |
| gpu_accuracy | High (Accurate) | Low (Fast); gpu_accuracy=0 | sim: GPU Mode: (Fast=Low, Accurate=High) | common/settings.cpp:IsGPULevelHigh:157; gpu_split.cpp:MaybeStart:81-86; dma_pusher.cpp:215; fence_manager.h:84,108,133; query_cache/query_cache.h:277; renderer_vulkan/vk_query_cache.cpp:260,1491; accuracy_parts.h:33 (macro/textura/flush/ordem de query) | Só há dois níveis (Low/High; não existe Normal). Low: libera o split da GPU (High impede), DMA lido sem flush, semáforos liberados sem esperar o fence (fence não atrasado), queries oclusivas imprecisas, sem flush/releitura das 4 partes de accuracy_parts.h. Detalhe em notes.md. | ajuda (Low habilita o split e tira esperas); imagem (Low pode perder partículas/dado lido pela CPU) | verificado (código); ganho não medido para High vs Low (ocarina-plan.md 626 só mediu em Low) |
| dma_accuracy | Default | padrão | sim: DMA Accuracy: | gpu_split.cpp:MaybeStart:81; dma_pusher.cpp:215; (Default segue gpu_accuracy) | Default: leitura de command list segura (flush de caches antes) só quando gpu_accuracy=High; Safe: sempre segura (e impede o split); Unsafe: nunca. | ajuda (Unsafe/Default em Low); anulada por gpu_accuracy enquanto Default | verificado |
| gpu_fence_behavior | Default | padrão | sim: GPU Fence Behavior: | fence_manager.h:84,108,133; query_cache/query_cache.h:277; buffer_cache/buffer_cache.h:355,449,2241 | Default segue gpu_accuracy. Balanced/Accurate atrasam o fence (operação só depois da GPU), Balanced faz runtime.Finish() em download novo de buffer, Accurate sincroniza escritas do buffer a cada bind e desliga as memos de binding de uniforme. | atrapalha (Balanced/Accurate); anulada por gpu_accuracy enquanto Default | verificado |
| vram_usage_mode | Conservative | Aggressive (hoje); ini de 11-11: Conservative | sim: VRAM Usage Mode: | video_core/vulkan_common/vulkan_device.cpp:CollectPhysicalMemoryInfo:1737,1742; video_core/buffer_cache/buffer_cache.h:78 (só #ifdef YUZU_LEGACY, Android) | Placa dedicada: Conservative limita a memória "do dispositivo" a 6 GiB + 1 GiB por fator de escala; Aggressive tira o teto (usa o heap menos 1/8 até 1 GiB). Os limites esperado/crítico do coletor do cache de texturas derivam desse número (texture_cache.h:85-98), então Aggressive deixa o cache segurar muito mais antes de apagar. O ramo de buffer_cache (liberar logo) só existe com YUZU_LEGACY (OFF, Android). | ajuda (menos GC/recriação de texturas; custa VRAM) | verificado (código); efeito em FPS: hipótese (7.10.24 mediu só o lado da memória) |
| nvdec_emulation | Cpu | padrão (Cpu) | sim: NVDEC emulation: | video_core/video_core.cpp:62; video_core/host1x/ffmpeg.cpp:173,390; video_core/host1x/nvdec.cpp:70; core/hle/service/am/service/native_video_decoder.cpp:360 | Off: sem decodificação de vídeo; Cpu: ffmpeg por software; Gpu: ffmpeg com decodificador de hardware. Só pesa em cenas de vídeo. | neutra fora de vídeo; ajuda (Gpu) em vídeo | verificado |
| max_anisotropy | Automatic | padrão | sim: Anisotropic Filtering: | video_core/textures/texture.cpp:MaxAnisotropy:49; video_core/renderer_vulkan/vk_texture_cache.cpp:3165 | Soma níveis de anisotropia ao sampler do jogo; Automatic soma (escala-1), isto é 0 em Res1X, igual a Default. | imagem (X16 mais nítido, custa GPU); Automatic = neutra em 1X | verificado |
| accelerate_astc | Gpu | Gpu (padrão) | sim: ASTC Decoding Method: | video_core/renderer_vulkan/vk_texture_cache.cpp:160,954,1908,2218; video_core/renderer_opengl/gl_texture_cache.cpp:238 | RTX não tem ASTC nativo (IsOptimalAstcSupported falso). Gpu: decodifica ASTC por compute; com astc_recompression != Uncompressed usa a rota de transcodificação na GPU (TakesAstcTranscodeRoute); Cpu/CpuAsynchronous: decodifica no processador (threads ImageTranscode). | ajuda (Gpu); a interação de 7.10.24 (Bc3 sem efeito de Gpu) foi tratada por 7.11.12 passo 1 no código atual | verificado (código); 7.10.24 medido no build antigo |
| frame_pacing_mode | Target_Auto | padrão | sim: Frame Pacing Mode (Vulkan only) | video_core/renderer_vulkan/vk_swapchain.cpp:AcquireNextImage:161-210 + vk_scheduler.h:Wait:214-250 | Auto: espera o tick sem teto. Target_N: com use_speed_limit, dorme+gira (yield) até o próximo múltiplo de 1/N s dentro da espera do swapchain. | neutra em Auto; atrapalha (gasta CPU girando) nos Target_N | verificado |
| astc_recompression | Uncompressed | Bc3 (hoje); ini de 11-11: Uncompressed | sim: ASTC Recompression Method: | video_core/renderer_vulkan/maxwell_to_vk.cpp:249; video_core/renderer_vulkan/vk_texture_cache.cpp:163,955,1909; video_core/texture_cache/util.cpp:612,944; video_core/surface.cpp:474 | Formato host das texturas ASTC (RTX não tem ASTC): RGBA8 (4 bytes/px), BC1 ou BC3 (1 byte/px). BC3 cai na rota de transcodificação na GPU quando accelerate_astc=Gpu e a textura é 2D simples; o resto cai na CPU. | ajuda (memória 1/4) / imagem (BC3 perde qualidade) / atrapalha (CPU de transcodificação se a rota recusar) | medido (gpu-contract-inventory.md 7.10.24: Bc3 com CPU 873 ms vs Uncompressed 34 ms) + verificado |
| sync_memory_operations | false | true no ini de 11-11; não consta da lista de hoje | sim: Sync Memory Operations | video_core/dma_pusher.cpp:356 (liga signal_sync); dma_pusher.cpp:167,359 (espera e dreno) | Num command list com o bit sync: drena a thread de trás (GpuSplit::Drain), cria um fence e a frente passa a esperar o fence antes da entrada seguinte. Ocarina: 390 drenos/s, 13 ms/s (ocarina-walk-design.md ~368). | atrapalha; diagnóstico (muda a contagem de drenos) | verificado + medido (13 ms/s) |
| force_max_clock (renderer_force_max_clock) | false | true | sim: Force maximum clocks (Vulkan only) | video_core/renderer_vulkan/renderer_vulkan.cpp:188; video_core/renderer_vulkan/vk_turbo_mode.cpp:Run:158-235 | Cria uma thread TurboMode com um SEGUNDO VkDevice que, enquanto o jogo submeter nos últimos 100 ms, despacha em laço um compute (64x64 grupos, atomics) e espera o fence. Em placa de mesa NVIDIA só adiciona carga; perfil: 16-22% de um núcleo e possível alongamento de espera de fence. | atrapalha (hipótese de impacto na GPU) / diagnóstico (thread extra no perfil) | verificado (código) + medido (perf-ledger.md 559: 22% de um núcleo); efeito em FPS: hipótese |
| use_disk_shader_cache | true | padrão (true) | sim: Use persistent pipeline cache | qt_common/render/emu_thread.cpp:30,82; yuzu_cmd/yuzu.cpp:339,351 (só frontends) | Decide se o frontend chama LoadDiskResources; sem ela pipeline_cache_filename fica vazio (nada carregado nem gravado em vulkan.bin/vulkan_pipelines.bin: vk_pipeline_cache.cpp:772-791). Nenhuma leitura no núcleo. | ajuda (true: menos compilação em jogo) | verificado |
| use_vulkan_driver_pipeline_cache | true | padrão | sim: Use Vulkan pipeline cache | video_core/renderer_vulkan/vk_pipeline_cache.cpp:455-457,480; video_core/renderer_vulkan/pipeline_cache_owner.h:Decide:58 | Política vk_pipeline_cache=auto (padrão): em NVIDIA e AMD proprietários o driver guarda o cache e NENHUM VkPipelineCache do emulador é criado; a opção só vale com a política em app ou em outro driver. | anulada por EDEN_POLICY vk_pipeline_cache (auto) na NVIDIA do usuário | verificado |
| enable_compute_pipelines | false | padrão | sim: Enable Compute Pipelines (Intel Vulkan Only) | video_core/vulkan_common/vulkan_device.cpp:648 | Só desfaz has_broken_compute, que CheckBrokenCompute (vulkan_device.h:1109) liga só no driver Intel Windows 0.405.0-0.405.285. | morta (NVIDIA; só Intel antigo) | verificado |
| use_video_framerate | false | padrão | sim: Sync to framerate of vídeo playback | core/hle/service/vi/conductor.cpp:GetNextTicks:119 | Durante vídeo NVDEC, o passo do vsync vai a 1.0 (ignora o limite de velocidade). Só em cenas de vídeo. | neutra | verificado |
| use_reactive_flushing | true | padrão (true) | sim: Enable Reactive Flushing | core/memory.cpp:RasterizerMarkRegionCached:482; video_core/texture_cache/image_info.cpp:32,147,188,231 | true: toda página com cópia em algum cache da GPU perde LEITURA e escrita no fastmem (só escrita se false), e a primeira leitura vai ao callback do JIT para sempre (12,5% da thread principal, draw-path-plan.md 20.2). false: imagens pitch-linear viram forced_flushed/dma_downloaded. | atrapalha (CPU do jogo) / imagem (false pode quebrar leitura de textura pela CPU) | verificado + medido (12,5% da thread principal, 19.1); teste sem código proposto em 20.2 |
| barrier_feedback_loops | true | padrão | sim: Barrier feedback loops | video_core/texture_cache/texture_cache.h:CheckFeedbackLoop:316 | Detecta textura amostrada que também é alvo de render e insere barreira (memorizado por serial). Custo por draw pequeno. | imagem (correção); atrapalha (pouco) | verificado |
| enable_buffer_history | false | padrão | sim: Enable buffer history | core/hle/service/nvnflinger/buffer_queue_producer.cpp:540,555,919 | Guarda o histórico de buffers do nvnflinger e responde GetBufferHistory; só o jogo que pergunta vê diferença. | neutra | verificado |
| use_optimized_vertex_buffers | false | padrão | não (ini) | video_core/buffer_cache/buffer_cache.h:1091-1094,2518-2521 | Lida só sob #ifdef __ANDROID__; no desktop o caminho otimizado é constexpr true. | morta (Android) | verificado |
| fast_gpu_time (gpu_clock) | Boost | Normal (por jogo, hoje); ini global: Boost | sim: GPU Clocks | video_core/gpu.cpp:137-147,333; video_core/gpu_timestamp.h:ReadGpuTimestamp:50 | Não muda a GPU real: divide o tempo (ns, ou ticks legados) que o jogo lê nos reports de timestamp por 4 (Boost) ou 16 (Overclock), ou 256/512 nos ticks legados. O jogo "vê" uma GPU mais rápida e para de baixar qualidade/resolução dinâmica. | imagem/comportamento do jogo (Normal: jogo pode reduzir qualidade); diagnóstico (muda o que o jogo mede) | verificado (código); efeito por jogo: hipótese |
| skip_cpu_inner_invalidation | false | padrão | sim: Skip CPU Inner Invalidation | video_core/rasterizer_interface.h:InnerInvalidation:146 | O único leitor é a implementação BASE de InnerInvalidation; RasterizerVulkan::InnerInvalidation (vk_rasterizer.cpp:1379) a sobrescreve e nunca lê a opção. Marcar true no Vulkan não muda nada (só OpenGL usaria a base). | morta (sobrescrita pelo Vulkan) | verificado |
| async_presentation | false (Android true) | true | sim: Enable asynchronous presentation (Vulkan only) | video_core/renderer_vulkan/vk_present_manager.cpp:132,165,190,314; video_core/renderer_vulkan/vk_swapchain.cpp:187 | Cria uma thread de apresentação; Present vira um enfileirar e o copy-to-swapchain+vkQueuePresent sai da thread da GPU. Sem ela a thread da GPU faz WaitWorker e a cópia. Com vsync Immediate a espera de apresentação já é mínima, então o ganho é pequeno (hipótese). | ajuda (tira a apresentação da thread de render); diagnóstico (a espera de apresentação some do ciclo da trás) | verificado (código); ganho: hipótese |
| fix_bloom_effects | false | padrão | sim: Fix bloom effects | video_core/renderer_vulkan/vk_texture_cache.cpp:1516; shader_recompiler/backend/spirv/emit_spirv_image.cpp:603 (#ifdef __ANDROID__) | A parte de shader (x0.98) existe só no Android. No desktop só força a cópia D32->cor pelo caminho de blit de depth no texture cache. | imagem (parcial) | verificado |
| emulate_bgr565 | false | padrão | não (ini) | video_core/vulkan_common/vulkan_device.cpp:MustEmulateBGR565:996; video_core/renderer_vulkan/vk_texture_cache.cpp:2860 | Emula o formato B5G6R5 quando o driver não o suporta. | imagem (só driver sem BGR565) | verificado (leitor) |
| use_asynchronous_shaders | false | true | sim: Enable asynchronous shader compilation | video_core/renderer_vulkan/vk_pipeline_cache.cpp:449,460,463,1142-1156,1559 | true: pipeline ainda não construído faz o draw ser PULADO (BuiltPipeline devolve nullptr) quando o draw tem >6 vértices/índices; mais: ativa threads de TRADUÇÃO nativa (VkPipelineTranslator, metade dos 15 construtores = 7 no 5700X) com espera de 3 ms, e o draw é pulado se não ficar pronto. false: tudo compila em linha na thread de trás. | ajuda (menos engasgo de compilação) / imagem (draws ausentes enquanto compila) / diagnóstico (contagem de draws por quadro varia) | verificado (código); efeito no Ocarina: hipótese |
| gpu_unswizzle_enabled | false | padrão | sim: GPU Unswizzle | video_core/renderer_vulkan/vk_texture_cache.cpp:1022,3529; video_core/texture_cache/texture_cache.h:104,1353 | Unswizzle na GPU só para imagens BCn 3D de um nível/camada e tamanho >= limite. | neutra (desligada; só textura 3D BCn) | verificado |
| gpu_unswizzle_texture_size, _stream_size, _chunk_size (gpu_unswizzle_texture_size / stream_size / chunk_size) | Large / Medium / Medium | padrão | sim (3 combos) | video_core/texture_cache/texture_cache.h:107,116,125 | Parâmetros do unswizzle de GPU (limite 256 MiB, chunk de 32 MiB); lidos só se gpu_unswizzle_enabled. | anulada por gpu_unswizzle_enabled=false | verificado |
| dyna_state | EDS2 | padrão (EDS2) | sim: Extended Dynamic State | video_core/vulkan_common/vulkan_device.cpp:665-697,1316; video_core/renderer_vulkan/vk_pipeline_cache.cpp:596 | Remove as extensões EDS1/2/3 acima do nível escolhido. EDS3 (só NVIDIA com suporte) torna dinâmicos blend/color-write/logic-op e reduz variantes de pipeline; perf-ledger.md 8.1 lista EDS3 vs EDS2 como medida pendente. | ajuda (EDS3: menos variantes; hipótese) / neutra em EDS2 | verificado (leitor); EDS3: hipótese |
| sample_shading_fraction (sample_shading) | 0 | padrão | sim: Sample Shading | video_core/renderer_vulkan/vk_graphics_pipeline.cpp:1805-1806 | Fração >0 liga sampleShadingEnable em todo pipeline gráfico (só tem efeito com amostras MSAA >1). | imagem / atrapalha (só com MSAA) | verificado |
| vertex_input_dynamic_state | true | padrão | sim: Vertex Input Dynamic State | video_core/vulkan_common/vulkan_device.cpp:701; video_core/renderer_vulkan/vk_pipeline_cache.cpp:637 | Mantém VK_EXT_vertex_input_dynamic_state (entrada de vertices dinâmica, menos variantes de pipeline) se a placa tem. | ajuda (menos variantes) | verificado (leitor); ganho: hipótese |
| debug (renderer_debug) | false | padrão | sim (aba Debug) | video_core/renderer_vulkan/renderer_vulkan.cpp:142,144; video_core/renderer_vulkan/vk_master_semaphore.cpp:44; shader_recompiler/frontend/maxwell/translate_program.cpp:537,588 | Liga camadas de validação e debug messenger e uma thread que espera cada valor do semáforo timeline (vk_master_semaphore.cpp:44-50); também é lida em translate_program.cpp (não traçado). | atrapalha muito (se true); diagnóstico | verificado |
| shader_feedback (renderer_shader_feedback) | false | padrão | sim (Debug) | video_core/vulkan_common/vulkan_device.cpp:1563 | Habilita VK_KHR_pipeline_executable_properties (estatísticas de shader do driver). | diagnóstico (só true) | verificado |
| nsight_aftermath (enable_nsight_aftermath) | false | padrão | sim (Debug) | video_core/vulkan_common/vulkan_device.cpp:489 | Diagnósticos NV (Aftermath) se o driver tem a extensão. | diagnóstico (só true) | verificado |
| disable_shader_loop_safety_checks | false | padrão | sim (Debug) | shader_recompiler/backend/spirv/emit_spirv.cpp:169 | Tira o contador de segurança (0x2000 iterações) de cada laço Repeat em SPIR-V. Muda o shader gerado (cache em disco: hipótese de invalidar). | ajuda (pouco; hipótese) / imagem (risco de travar a GPU) | verificado (leitor); custo: hipótese |
| renderdoc_hotkey (enable_renderdoc_hotkey) | false | padrão | sim (Debug) | core/core.cpp:336 | Carrega a API do RenderDoc na partida. | diagnóstico | verificado |
| patch_old_qcom_drivers | false | padrão | não (ini) | video_core/vulkan_common/vulkan_device.cpp:551 (dentro de bloco Android) | Override do patch BCn do driver Qualcomm. | morta (Android) | verificado |
| disable_buffer_reorder | false | padrão | sim (Debug: Disable buffer reorder) | video_core/renderer_vulkan/vk_buffer_cache.cpp:CanReorderUpload:470; video_core/gpu.cpp:67 (só o anúncio [Policy]) | true proibe reordenar cópias de upload para a command buffer de upload (CanReorderUpload devolve false): uploads ficam em ordem no comando principal. | atrapalha (se true) / diagnóstico | verificado |

### Core

| ini key (membro) | padrão | valor do usuário | na UI | lido por | o que faz na nossa árvore | veredito | grau |
|---|---|---|---|---|---|---|---|
| use_multi_core | true | padrão | sim: Multicore CPU Emulation | core/core.cpp:139,166; core/hle/service/vi/conductor.cpp:105,132; core/perf_stats.cpp:139 | true: 4 núcleos de CPU emulados em threads do host e o relógio de parede; false: um núcleo, limite de velocidade feito por SpeedLimiter::DoSpeedLimiting. | ajuda | verificado |
| memory_layout_mode | 4 GB | 12 GB (memory_layout_mode=4) | sim: Memory Layout | core/hle/kernel/board/nintendo/nx/k_system_control.cpp:48,64; core/core.cpp:140,167,178 | Tamanho de DRAM que o kernel emulado anuncia ao jogo (4/6/8/10/12 GB) e flag extended_memory_layout. Não mexe no uso da GPU; mais DRAM convidada = mais reserva de memória do host (não traçado). | neutra para velocidade; muda o que o jogo vê (comparação com Fritchii usa 8 GB: ocarina-walk-design.md ~366) | verificado (leitor); custo de RAM do host: não traçado |
| use_speed_limit | true | padrão | sim (caixa de speed_limit) | core/hle/service/vi/conductor.cpp:GetNextTicks:106; video_core/renderer_vulkan/vk_swapchain.cpp:54; vk_scheduler.h:227; core/perf_stats.cpp:140 | true: o vsync do jogo anda a 60 Hz * (100/speed_limit). false: speed_scale=0,01 no GetNextTicks (período do vsync /100): o jogo roda "desbloqueado" no que a GPU/CPU derem; o modo de apresentação também passa a trocar Fifo por Mailbox. | ajuda (false = teto de FPS descoberto, mas o jogo anda mais rápido: só para medir); diagnóstico | verificado |
| speed_limit | 100 | padrão | sim: Limit Speed Percent | common/settings.cpp:SpeedLimit; conductor.cpp:109,134; core/core_timing.cpp:247; perf_stats.cpp:146 | Percentual da velocidade (escala o período do vsync; com sync_core_speed também o relógio do jogo). | neutra | verificado |
| slow_speed_limit, turbo_speed_limit, current_speed_mode (slow_speed_limit / turbo_speed_limit / current_speed_mode) | 50 / 200 / Standard | padrão | sim (atalhos; sem rótulo de menu) | common/settings.cpp:SpeedLimit:423; video_core/renderer_vulkan/vk_swapchain.cpp:55 | Limites dos atalhos de velocidade; current_speed_mode=Turbo faz o swapchain tratar como sem limite. | neutra (só quando o atalho é usado) | verificado |
| sync_core_speed | false | padrão | sim: Synchronize Core Speed | core/core_timing.cpp:ScaleClockTicks:245 | Escala o contador do jogo (CNTPCT) por speed_limit/100. | neutra (a 100%) | verificado |

### Cpu (Cpu, CpuDebug, CpuUnsafe)

| ini key (membro) | padrão | valor do usuário | na UI | lido por | o que faz na nossa árvore | veredito | grau |
|---|---|---|---|---|---|---|---|
| cpu_backend | Dynarmic (HAS_NCE só em ARM64) | padrão (0) | sim: Backend: (só se HAS_NCE) | common/settings.cpp:SetNceEnabled:199 (nenhum leitor no core fora disso) | NCE só existe em ARM64; no Windows x86 é sempre Dynarmic. | morta no Windows (só uma opção) | verificado |
| cpu_accuracy | Auto | padrão (Auto) | sim: Accuracy: | core/arm/dynarmic/arm_dynarmic_64.cpp:292; core/arm/dynarmic/arm_dynarmic_32.cpp:212; common/settings.cpp:IsFastmemEnabled | Auto: flags inseguros UnfuseFMA + IgnoreGlobalMonitor e fastmem_address_space_bits=64. Accurate: sem nada disso. Unsafe: usa os cpuopt_unsafe_*. Paranoid: sem otimizações. Debugging: usa os cpuopt_* (só aqui eles valem). | ajuda (Auto/Unsafe); neutra | verificado |
| fast_cpu_time (cpu_clock) | Normal (1020 MHz) | padrão (Normal) | sim: CPU Clocks | core/core_timing.cpp:ScaleClockTicks:241 (CpuClockTargetMhz:31) | Escala o contador (CNTPCT) que o JOGO lê por 1734/1020 (Boost) ou 2040/1020 (Overclock): não acelera a emulação; o jogo mede mais tempo por ciclo e pode ajustar carga (hipótese). | diagnóstico/comportamento do jogo; neutra em Normal | verificado (leitor); efeito no jogo: hipótese |
| use_custom_cpu_ticks | false | padrão | sim (pareada a cpu_ticks) | core/core_timing.cpp:GetNextTickCount:207 | Troca os ticks por slice por um valor fixo. | neutra (false) | verificado |
| cpu_ticks | 16000 | padrão | sim: Custom CPU Ticks | core/core_timing.cpp:208 | Ticks fixos (só com use_custom_cpu_ticks). | anulada por use_custom_cpu_ticks=false | verificado |
| cpuopt_* (cpuopt_* de Debugging (11 chaves: page_tables, block_linking, return_stack_buffer, fast_dispatcher, context_elimination, const_prop, misc_ir, reduce_misalign_checks, fastmem, fastmem_exclusives, recompile_exclusives)) | true | padrão | sim (Debug > CPU, só com cpu_accuracy=Debugging) | core/arm/dynarmic/arm_dynarmic_64.cpp:295-326; core/arm/dynarmic/arm_dynarmic_32.cpp:214-245 | Lidas SÓ no ramo cpu_accuracy=Debugging do switch; com Auto (o do usuário) não tem efeito. | anulada por cpu_accuracy (só Debugging) | verificado |
| cpuopt_ignore_memory_aborts | true | padrão | sim (Debug > CPU) | core/arm/dynarmic/arm_dynarmic_64.cpp:32 (construtor dos callbacks, vale em todo nível); core/arm/dynarmic/arm_dynarmic_64.cpp:329 (Debugging) | true: acessos a memória inválida não parem o JIT; o construtor lê em qualquer accuracy. | neutra (true) | verificado |
| cpuopt_unsafe_host_mmu (cpuopt_unsafe_host_mmu (fastmem)) | true | padrão | sim: Enable Host MMU Emulation (fastmem) | common/settings.cpp:IsFastmemEnabled:181; core/arm/dynarmic/arm_dynarmic_64.cpp:336; core/memory.cpp:59 | Fastmem em Unsafe; em Auto/Accurate/Paranoid o fastmem fica ligado no Windows sem consultar a chave (só Debugging usa cpuopt_fastmem). Desligar derruba a velocidade do JIT. | ajuda (fastmem); anulada por cpu_accuracy fora de Unsafe | verificado |
| cpuopt_unsafe_* (cpuopt_unsafe_unfuse_fma / reduce_fp_error / inaccurate_nan / fastmem_check / ignore_global_monitor) | true | padrão | sim: Unfuse FMA, Faster FRSQRTE..., Inaccurate NaN, Disable address space checks, Ignore global monitor | core/arm/dynarmic/arm_dynarmic_64.cpp:340-352; core/arm/dynarmic/arm_dynarmic_32.cpp:259-271 | Só lidas com cpu_accuracy=Unsafe. Em Auto o emulador liga sozinho UnfuseFMA, IgnoreGlobalMonitor e address_space_bits=64 (equivale a unfuse_fma, ignore_global_monitor e fastmem_check). | anulada por cpu_accuracy (só Unsafe) | verificado |
| cpuopt_unsafe_ignore_standard_fpcr | true | padrão | sim (32 bits) | core/arm/dynarmic/arm_dynarmic_32.cpp:265 | Só ARM 32 bits e só em Unsafe. | anulada por cpu_accuracy; morta no 64 bits | verificado |

### System

| ini key (membro) | padrão | valor do usuário | na UI | lido por | o que faz na nossa árvore | veredito | grau |
|---|---|---|---|---|---|---|---|
| use_docked_mode | Docked (Android: Handheld) | padrão (Docked) | sim: Console Mode: | common/settings.cpp:IsDockedMode; core/hle/service/am/service/graphics_supervisor.cpp:1256; vi/system_display_service.cpp:119; am/service/common_state_getter.cpp:189; apm/apm_controller.cpp:72 | Modo de operação que o jogo vê: Docked -> resolução máxima (modo 4 = 2560x1440 no FE) e PerformanceMode Boost; Handheld -> modo 2 (1080p) e Normal. É uma alavanca real de custo de GPU/CPU (menos pixels). | atrapalha (Docked renderiza mais pixels) / ajuda (Handheld); imagem | verificado (leitor); ganho: hipótese (não medido aqui) |
| language_index, region_index, time_zone_index (language_index / region_index / time_zone_index) | EnglishAmerican / Usa / Auto | padrão | sim | core/hle/service/set/settings_server.cpp:117-196; core/core.cpp:210 | Valores que o jogo lê dos serviços de configuração. | neutra | verificado |
| custom_rtc* (custom_rtc_enabled / custom_rtc / custom_rtc_offset) | false | padrão | sim | core/hle/service/glue/time/standard_steady_clock_resource.cpp:26; core/core.cpp:216 | Relógio de parede personalizado. | neutra | verificado |
| rng_seed* (rng_seed_enabled / rng_seed) | false | padrão | sim | core/hle/kernel/k_process.cpp:121; core/loader/nro.cpp:278 | Semente fixa do RNG e do ASLR (reprodutibilidade). | diagnóstico (true torna rodadas mais comparáveis; hipótese) | verificado |
| device_name | Eden | padrão | sim: Device Name | core/hle/service/set/settings_server.cpp:239 | Nome do aparelho dos serviços de rede. | neutra | verificado |
| current_user | 0 | padrão | sim (perfil) | core/hle/service/acc/profile_manager.cpp:63 | Usuário ativo. | neutra | verificado |

### Audio

| ini key (membro) | padrão | valor do usuário | na UI | lido por | o que faz na nossa árvore | veredito | grau |
|---|---|---|---|---|---|---|---|
| output_engine, output_device, input_device (sink_id / audio_output_device_id / audio_input_device_id) | Auto | padrão | sim: Output Engine / Device | audio_core/audio_core.cpp:26-28; audio_core/sink/sink_details.cpp:75 | Escolhe o backend e o dispositivo de áudio (Null existe); o renderizador roda numa thread do ADSP. | neutra (o áudio não entra no ritmo de quadros; só se o dispositivo travar: hipótese) | verificado (leitor) |
| volume, audio_muted (volume / audio_muted) | 100 / false | volume=61 | sim | common/settings.cpp:Volume; core/hle/service/audio/audio_controller.cpp:95,102 | Ganho de saída; muted zera. Não muda custo. | neutra | verificado |
| sound_index | Stereo | padrão (1) | sim: Sound Output Mode: | nenhum leitor em src/ fora da UI/ini | Sem leitor no núcleo: o modo de som que o jogo vê vem de outro lugar (não traçado). | morta (não achei leitor) | verificado (grep); serviço de áudio não traçado |
| dump_audio_commands | false | padrão | sim (Debug) | audio_core/adsp/apps/audio_renderer/command_list_processor.cpp:77,95 | Despeja as command lists de áudio. | diagnóstico | verificado |

### Debugging, Miscellaneous

| ini key (membro) | padrão | valor do usuário | na UI | lido por | o que faz na nossa árvore | veredito | grau |
|---|---|---|---|---|---|---|---|
| use_auto_stub | false | true | sim (Debug) | core/hle/service/service.cpp:ReportUnimplementedFunction:103 | Servico/comando HLE não implementado responde ResultSuccess em vez de erro, após gravar o relatório e o UNIMPLEMENTED_MSG. Esconde falha (ex.: prepo:u 10500 do Ocarina gera object_id lixo e um svc Break ignorado: ocarina-plan.md 855-860). | diagnóstico (esconde falha em silêncio) ; neutra para velocidade | verificado + medido (ocarina-plan.md 855) |
| use_gdbstub, gdbstub_port (use_gdbstub / gdbstub_port) | false / 6543 | padrão | sim (Debug) | core/core.cpp:976,657; core/hle/kernel/k_process.cpp:1026 | Liga o depurador GDB (muda também o JIT: check_halt_on_memory_access). | atrapalha (true) | verificado |
| program_args | vazio | padrão | sim | core/loader/nro.cpp:211; core/loader/nso.cpp:146 | Argumentos de homebrew. | neutra | verificado |
| dump_exefs, dump_nso (dump_exefs / dump_nso) | false | padrão | sim (Debug) | core/file_sys/patch_manager.cpp:362,419 | Despeja ExeFS/NSO em disco. | diagnóstico | verificado |
| dump_guest_shaders, dump_macros (dump_guest_shaders / dump_macros) | false | padrão | sim (Debug) | video_core/renderer_vulkan/vk_pipeline_cache.cpp:1253,1703; video_core/macro.cpp:1465; shader_environment.cpp:570 | Despejo de shaders e macros em disco (pesado). | diagnóstico (atrapalha se true) | verificado |
| idem (enable_fs_access_log / reporting_services / quest_flag / use_dev_keys / use_debug_asserts / extended_logging) | false | padrão | sim (Debug) | core/hle/service/filesystem/fsp/fsp_srv.cpp:187; core/reporter.cpp:371; set/settings_server.cpp:207; crypto/key_manager.cpp:568; common/assert.cpp:17; common/logging.cpp:283 | Log de acesso ao sistema de arquivos, relatórios, flag quest, chaves de desenvolvimento, asserts de debug, log estendido (limite 1 GiB). | diagnóstico | verificado |
| idem (disable_macro_jit / disable_macro_hle) | false | padrão | sim (Debug) | video_core/engines/maxwell_3d.cpp:80; video_core/macro.cpp:1387,1457 | true: macros no interpretador / sem programas HLE de macro (e dispara RefreshParameters a cada macro). Troca os caminhos mais rápidos por lentos. | atrapalha (true) | verificado |
| idem (enable_all_controllers / perform_vulkan_check / disable_web_applet) | false / true / true | padrão | sim (Debug) | yuzu/applets/qt_controller.cpp:494; yuzu/main.cpp:102; core/hle/service/am/frontend/applet_web_browser.cpp:263,321 | Controles extras, checagem de Vulkan na partida do Qt, bloqueio do navegador. | neutra | verificado |
| gpu_log_level | Off | padrão (0) | sim (Debug) | video_core/gpu_logging/gpu_logging.cpp:IsActive:302; vulkan_device.cpp:InitializeGPULogging:1796 | Off = logger da GPU desligado; as outras opções gpu_log_* só valem se o nível não for Off. | diagnóstico (atrapalha se ligado) | verificado |
| gpu_log_* (gpu_log_vulkan_calls / gpu_log_shader_dumps / gpu_log_memory_tracking / gpu_log_driver_debug / gpu_log_ring_buffer_size) | true / false / true / true / 512 | padrão | só alguns (Debug) | video_core/renderer_vulkan/vk_scheduler.cpp:132,486,533; vulkan_common/vulkan_memory_allocator.cpp:139; vulkan_device.cpp:1820-1825 | Todas lidas atrás de GPU::Logging::IsActive() ou depois do early-return de gpu_log_level=Off. | anulada por gpu_log_level=Off (defaults true não custam nada) | verificado |
| frame_stats_window_s | 4 | padrão | sim: FrameStats window: | video_core/frame_stats_session.cpp:137 | Janela do FrameStats (só com EDEN_BACK_THREAD_STATS). | diagnóstico | verificado |
| debug_knobs | 0 | padrão | sim (Debug) | nenhum leitor em src/ fora de android/native.cpp (GetDebugKnobAt só é chamada pelo JNI) | Máscara de bits para testes; nenhum código do desktop a consulta. | morta (Android) | verificado (grep GetDebugKnobAt) |
| record_frame_times (bool simples, não Setting) (record_frame_times) | false | false | não | só frontend_common/config.cpp:304,610 | Lido/gravado no ini e nunca consultado. | morta | verificado (grep) |
| idem (serial_battery / serial_unit) | sorteado | omitido do arquivo | sim (Debug) | core/hle/service/set/system_settings_server.cpp:1017,1039 | Números de série sintéticos. | neutra | verificado |
| log_filter | *:Info | "*:Info xxxKernel.SVC:Tracexxx" (regra inválida, 1 linha de erro por log) | sim (Debug) | common/logging.cpp:398; core/launch_params.cpp:159 | Filtro de classes do log. Info é o mínimo para as linhas [Policy]/[Shaders]/FrameStats que os relatórios leem. | diagnóstico | verificado |
| flush_line (log_flush_line) | false | true | sim (Debug) | common/logging.cpp:278,428 | Descarrega o log a cada linha (I/O por linha na thread que loga). | atrapalha (pouco; hipótese) / diagnóstico | verificado (leitor) |
| idem (censor_username / first_launch) | true / true | padrão | sim / não | common/logging.cpp:259 | Esconde o nome de usuário no log; first_launch é só do frontend. | neutra | verificado |

### Data Storage, Network, Services, LibraryApplet, WebService (uma linha cada)

| ini key (membro) | padrão | valor do usuário | na UI | lido por | o que faz na nossa árvore | veredito | grau |
|---|---|---|---|---|---|---|---|
| idem (use_virtual_sd / ext_content_from_game_dirs / gamecard_*) | true / true / false | padrão (diretórios apontam para eden-fefw) | parte | qt_common/game_list/worker.cpp:393; core/core.cpp:412-416 | use_virtual_sd: nenhum leitor em src/ (grep); gamecard e ext_content mudam só o que o jogo vê em armazenamento. | use_virtual_sd: morta; resto neutra | verificado (grep) |
| idem (network_interface / airplane_mode) | vazio / true | padrão | sim | core/hle/service/ldn/user_local_communication_service.cpp:102; internal_network | Interface de rede dos serviços LDN/BSD; airplane_mode=true não cria a sessão de rede (hipótese). | neutra | verificado (leitor); efeito: hipótese |
| idem (*_applet_mode (16), enable_overlay) | HLE/LLE por applet | padrão | sim | core/hle/service/am/service/library_applet_creator.cpp:31 (macro X(Name,name)); am/applet_manager.cpp:268 | LLE/HLE de cada applet de biblioteca. | neutra | verificado |
| idem (web_api_url / eden_username / eden_token) | - | omitidos | sim | network/announce_multiplayer_session.cpp:25,149 | Multiplayer/web service. | neutra | verificado |
