# Desenho Argon — Plano de Implementação para Destravar Zelda: Ocarina of Time (64-bit) na Sacada (de ~24 FPS para 42–52+ FPS)

Data: 2026-11-20  
Autor: Planejador / Auditor Argon  
Base: `origin/dev` (`f5b17030`)  
Diagnóstico de referência: [`AnáliseArgon.md`](file:///home/antigravity/xDarkWindx/Vibeden/An%C3%A1liseArgon.md)  
Política geral: [`AGENTS.md` 4 e 4.1](file:///home/antigravity/xDarkWindx/Vibeden/AGENTS.md) — **Velocidade e imagem certa vencem arquitetura rígida; na dúvida entre exato e lento e relaxado e rápido, o rápido** (com modo exato selecionável, linha de log e contador).

---

## 0. Visão Geral dos 3 Lotes e Orçamento de Tempo na `GPUBack` (`E`)

O desenho ataca os **4 pontos estruturais** identificados em [`AnáliseArgon.md`](file:///home/antigravity/xDarkWindx/Vibeden/An%C3%A1liseArgon.md), divididos em **3 lotes independentes e incrementais** (cada item em commit próprio para `git bisect`):

| Lote | Ponto Atacado | Itens (Commits) | Ganho Esperado na `GPUBack` (`E`) |
|---|---|---|---|
| **Lote A** | **Ponto 3A (Buffer Cache em `PrepareDraw`):** regressão do `BC-U1`, bancos de UBO nativos de 64 KiB (`0x10000`) e SSBOs limpos | **A1 (`BC-U1-Fix`)** · **A2 (`BC-NB1` Native Bank Tracked/Skip)** · **A3 (`BC-S1` Storage Sync Memo)** | **`-5,2 a -6,5 ms/quadro`** (`StageBuffers` + `StorageBind`: de `6,48 ms` no Lote 2 para `~1,0–1,3 ms/f`) |
| **Lote B** | **Ponto 3B (Texture Cache em `PrepareDraw`):** descritores escalares de textura sem tabela (`table draws = 0%`, 81,9% de coerência) | **B1 (`TC-M1` Scalar Texture Descriptor Memo por Pipeline)** | **`-4,0 a -5,0 ms/quadro`** (`Handles` + `Resolve` + `PushImages`: de `6,78 ms` para `~1,8–2,5 ms/f`) |
| **Lote C** | **Ponto 2 (`other busy` ~11 ms no Anel) + Ponto 1/4 (Paralelismo `Front ‖ E ‖ R` e `TurboMode`):** 2,68M entradas/s no anel, compute inline uploads, `Finish()` em listas GPU, mesh draws em `R` e `TurboMode` | **C1 (`RING-P1` `Kind::Pairs` + Macro/Compute Sink)** · **C2 (`KC-U1` Compute Inline Upload Relaxed)** · **C3 (`LW-C1` Copy-on-Write de List Pages sem `Finish()`)** · **C4 (`RT-M1` Mesh Draws Postados + `TurboMode` Throttle)** | **`-4,5 a -6,0 ms/quadro` em `other busy`** + **`-3,5 ms/f` de bloqueios `Finish()`/`LendDraw`** |

---

## LOTE A — Buffer Cache no Caminho Quente de `PrepareDraw` (Ponto 3A)

### Item A1 (`BC-U1-Fix`): Conserto da Regressão de `+1,90 ms/f` em `UniformStreamReuse` e Bypass Resiliente

#### 1. Problema Verificado no Código
Em [`src/video_core/buffer_cache/uniform_stream_reuse.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/uniform_stream_reuse.h) e [`src/video_core/buffer_cache/buffer_cache.h:1422-1491`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1422-L1491):
1. **Despejo na tabela 2-way (`ways`) em todo miss (`92,5%` dos binds no Ocarina):** [`Table::Find` (`linhas 111-129`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/uniform_stream_reuse.h#L111-L129) testa 3 candidatos (`copies[index]` + 2 `HashedWay`) — fazendo até 3 `std::memcmp` de ~3,1 KiB quando o endereço coincide — e em todo miss faz `std::swap(entry, way)`. No Fritchii ([`xFritchx/src/video_core/buffer_cache/uniform_stream_reuse.h:303`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/uniform_stream_reuse.h#L303)), `range_reuse` (`EXP17`) vem **desligado por padrão (`false`)** porque polui o cache e adiciona overhead em todo miss.
2. **Reset prematuro de `miss_streak` ([`linha 116`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/uniform_stream_reuse.h#L116)) e `address` variável:** no Ocarina, o endereço GPU do UBO muda em `3,115 de 5,43 binds/draw` e a taxa de hit é de apenas `7,5%` a `14,8%`. Quando um slot tem ~12% de hit rate (1 hit a cada 7 misses), zerar `miss_streak[index] = 0` no primeiro hit impede que ele alcance `MissStreakLimit = 8`, forçando **duplo `memcpy` de ~3,1 KiB** ([`buffer_cache.h:1482-1484`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1482-L1484): `memcpy` para `verdict.fill->data` na arena + `memcpy` para `span.data()`) em ~90% dos draws do quadro!
3. **Comparação desnecessária quando `address` mudou (política relaxada/rápida):** no Ocarina, quando o jogo desliza o ponteiro do constant buffer (`address != entry.address`), fazer `memcmp` ou manter o slot fora de bypass desperdiça largura de banda de memória.

#### 2. Especificação Exata para o Codador
* **Arquivos a editar:**
  - [`src/video_core/buffer_cache/uniform_stream_reuse.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/uniform_stream_reuse.h)
  - [`src/video_core/buffer_cache/buffer_cache.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h)
  - [`tests/unit/video_core/test_uniform_stream_reuse.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/tests/unit/video_core/test_uniform_stream_reuse.cpp) (atualizar testes unitários)
* **Mudanças em [`uniform_stream_reuse.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/uniform_stream_reuse.h):**
  1. **Remover a tabela 2-way `NumHashed` do caminho padrão:** manter apenas `NumPrivate = NumStages * NumSlots` (`90` entradas, arena de `90 * 4096 = 360 KiB` que cabe inteira no L2 do Ryzen 5700X, em vez de `2,4 MiB` que expulsa o L2!).
  2. **Fast-path de bypass antes de ler a memória do guest:** adicionar um método `[[nodiscard]] bool IsBypassed(std::size_t stage, std::uint32_t slot) noexcept` em `Table`:
     ```cpp
     [[nodiscard]] bool IsBypassed(std::size_t stage, std::uint32_t slot) noexcept {
         if (stage >= NumStages || slot >= NumSlots) {
             return true;
         }
         const std::size_t index = stage * NumSlots + slot;
         std::uint32_t& direct = direct_left[index];
         if (direct != 0) {
             if (--direct == 0) {
                 miss_streak[index] = MissStreakLimit / 2; // probe window: 4 misses re-enter bypass
             }
             return true;
         }
         return false;
     }
     ```
     *Por que isso é crucial:* quando o slot está em bypass (`direct != 0`), [`BufferCache<P>::BindStreamUniformReused`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1440-L1448) retorna `false` **antes** mesmo de traduzir `GetPointer` ou copiar para `uniform_reuse_scratch`, caindo direto no `ReadBlockUnsafe(device_addr, span.data(), size)` original!
  3. **Histerese no `miss_streak` (não zerar com 1 hit isolado):**
     - Em `Table::Find`, quando há **Hit** (`entry.valid && entry.tick == epoch && entry.size == size && std::memcmp(entry.data, current, size) == 0`):
       - Em vez de `miss_streak[index] = 0;`, fazer:
         `miss_streak[index] = miss_streak[index] >= 2 ? miss_streak[index] - 2 : 0;`
       - Assim, um slot precisa de pelo menos **1 hit a cada 2 misses (>33% hit rate)** para não entrar em bypass; slots com 7%–15% de hit rate entram em bypass rapidamente e param de pagar duplo `memcpy`.
     - Quando saímos de um ciclo de `BypassBinds = 64` (`--direct == 0`), iniciar `miss_streak[index] = MissStreakLimit / 2` (`4`) e `copies[index].valid = false`: se os próximos 4 binds falharem, ele volta imediatamente para mais 64 binds de bypass sem desperdiçar 8 misses seguidos!
  4. **Comparação direta no slot privado (`copies[index]`):**
     - Sem o `std::swap(entry, way)` e sem varrer `candidates[3]`, `Table::Find` olha apenas `Copy& entry = copies[index]`.

---

### Item A2 (`BC-NB1`): Rastreamento Leve por Página e Skip `O(1)` para Bancos de UBO Nativos (`size > 4 KiB` / `0x10000`)

#### 1. Problema Verificado no Código
No Ocarina, a linha `Unified memory` ([`20261118-061819`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-18-macros-4d3910d/20261118-061819_Main_custom_4d3910d_ocarina.txt.gz)) mostra **`cached uniform: 2.31/draw, 77.7 KiB/draw`** (~6.700 binds/quadro = ~150.000 binds/s, média de 33,6 KiB por bind).
Por quê? Porque shaders nativos (NVN2) declaram os bancos `c0, c1, c2, c3+` com tamanho `0x10000` (64 KiB). Em [`BufferCache<P>::BindHostGraphicsUniformBuffer`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1332-L1334), como `size > 4096` (`uniform_buffer_skip_cache_size`), `use_fast_buffer` é `false` e o bind chama [`SynchronizeBuffer(buffer, device_addr, size)`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1392) em toda draw call!
Mesmo quando `SynchronizeBuffer` não sobe nada, ele varre os `WordManager`s de 64 KiB (`ForEachUploadRange`) 6.700 vezes por quadro; e quando a CPU ou uma constante `cb_data` tocou 1 palavra numa página de 64 KiB, ou quando o offset deslizou pelo mesmo buffer, ele paga o preço completo.

No Fritchii ([`xFritchx/src/video_core/buffer_cache/buffer_cache.h:4557-4607, 5859-6066`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/buffer_cache.h#L4557-L4607) e `UniformKeepBefore` nas [`linhas 4887-4928`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/buffer_cache.h#L4887-L4928)), há dois cortes complementares que podemos unificar de forma muito mais enxuta usando a infraestrutura que o Vibeden **já possui** do `BC-G1` (`memory_tracker.DirtyGenerationSum` + `GeometryBindingMemo::SyncMemo` em [`geometry_binding_memo.h:77-116`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/geometry_binding_memo.h#L77-L116)):

#### 2. Especificação Exata para o Codador
* **Política:** estender `uniform_stream_reuse` (ou nova política `uniform_cache_memo=off|on|verify`, padrão **`on`** no `dev`, registrada em [`src/core/policy_registry.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/core/policy_registry.h) e [`docs/env-switches.md`](file:///home/antigravity/xDarkWindx/Vibeden/docs/env-switches.md)).
* **Mecanismo 1 — `SynchronizeUniformCached` com Memo de `DirtyGenerationSum` por `(stage, index)` (5 × 18 = 90 slots):**
  - Em [`BufferCache<P>::BindHostGraphicsUniformBuffer`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1391-L1394) (e em [`BindHostComputeUniformBuffers`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1560)), no caminho `CachedUniform` (`!use_fast_buffer`):
  - Manter uma tabela `UniformSyncMemo` de `5 * 18` slots (exatamente como `geometry_sync_memo` em [`buffer_cache.h:2205-2252`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L2205-L2252)):
    - Chave `SyncKey`: `{buffer_id, binding_epoch, device_addr, size, dirty_sum}` onde `dirty_sum` vem de `memory_tracker.DirtyGenerationSum(device_addr, size, before)`.
    - **Otimização adicional O(1) para o caso onde o offset desliza dentro do mesmo `Buffer` (muito comum nos bancos `0x10000` do Ocarina!):**
      - Se `buffer_id` e `binding_epoch` são os mesmos do último bind do slot, e `[device_addr, device_addr + size)` está contido no intervalo `[buffer.CpuAddr(), buffer.CpuAddr() + buffer.SizeBytes())`, consultar `memory_tracker.DirtyGenerationSum(buffer.CpuAddr(), buffer.SizeBytes(), buf_dirty_sum)` **se `buffer.SizeBytes() <= 1_MiB`**, ou `DirtyGenerationSum(device_addr, size, dirty_sum)`.
      - Ainda melhor: se o último `SynchronizeBuffer` naquele `(stage, index)` deixou o intervalo `[memo.device_addr, memo.device_addr + memo.size)` limpo com `dirty_sum == before`, ou se o buffer inteiro (`buffer.SizeBytes() <= 256_KiB`) foi sincronizado e `buf_dirty_sum` não mudou, **`SynchronizeBuffer` é pulado em `O(1)`** (retornando `true` para `uniform_cache_hits[0]++`)!
* **Mecanismo 2 — Fast Rebind sem Leitura de Memória no `UniformStreamReuse` quando a Página Está Rastreada e `dirty_sum` Não Mudou (`UBO_KEEP`):**
  - Em [`BufferCache<P>::BindStreamUniformReused`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1440-L1455):
  - Antes de ler os bytes do guest (`GetPointer` / `ReadBlockUnsafe`) e antes de fazer `std::memcmp` de até 4 KiB:
  - Verificar se a entrada privada do slot `entry = uniform_reuse->PrivateEntry(stage, index)` já está válida no `epoch` atual (`entry.valid && entry.tick == epoch && entry.address == device_addr && entry.size == size`).
  - Se estiver, e se `entry.tracked_clean` for verdadeiro e `memory_tracker.DirtyGenerationSum(device_addr, size, now_sum)` retornar `now_sum == entry.dirty_sum` (e `!gpu_memory->HasPendingCachedWrites()`):
    - **Pular a leitura da memória do guest e o `std::memcmp`!** Fazer `runtime.RebindStreamUniform(entry.ref, size)` diretamente em `O(1)`!
    - *(No modo `verify`, ler a memória e fazer `std::memcmp` para confirmar `verify_mismatches == 0`.)*
  - Quando um slot é preenchido ou validado via `memcmp`, gravar `entry.tracked_clean = !memory_tracker.IsRegionCpuModified(device_addr, size) && memory_tracker.DirtyGenerationSum(device_addr, size, entry.dirty_sum)`.
* **Mecanismo 3 — Bone Palettes de 4–16 KiB no Ocarina (`EXP116` do Fritchii):**
  - Sob política relaxada/rápida (`uniform_stream_reuse=on`), elevar `MaxBytes` (e `DEFAULT_SKIP_CACHE_SIZE` no Vulkan) de `4_KiB` (`4096`) para **`16_KiB` (`16384`)** (como [`UniformStreamMaxBytes()` em `xFritchx/src/video_core/buffer_cache/uniform_stream_reuse.h:76-83`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/uniform_stream_reuse.h#L76-L83)):
    - "OoT's skinned models bind 7-13 KiB bone palettes about 8 times a frame each, with the same bytes within the frame."
    - Com `NumPrivate = 90` slots e `MaxBytes = 16384`, a arena privada tem apenas `90 * 16 KiB = 1,44 MiB` (menor que os `2,4 MiB` atuais!), e as bone palettes de 7–13 KiB passam a ser reutilizadas pelo stream buffer em vez de forçar uploads no `BufferCache`!

---

### Item A3 (`BC-S1`): Memo de Sincronização de Storage Buffers (`StorageSyncMemo`)

#### 1. Problema Verificado no Código
No log [`20261120-083545`](file:///home/antigravity/xDarkWindx/Vibeden/ConversaDefinitiva.md#L580), `storage bind` + sincronização de SSBOs em `BindHostStageBuffers` custam **`~1,23 a 1,86 ms/quadro`**. Em [`BufferCache<P>::SynchronizeAndMarkStorageBinding`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1520-L1555), todo draw chama `SynchronizeBuffer(buffer, sync_addr, sync_size)` para cada SSBO habilitado, mesmo quando nenhuma página daquele SSBO recebeu escrita da CPU desde o último draw.
No Fritchii ([`xFritchx/src/video_core/buffer_cache/buffer_cache.h:6748-6776`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/buffer_cache.h#L6748-L6776)), `EDEN_NX2_STORAGE_SYNC_MEMO=1` vem **ligado por padrão** desde 11/11 (0 diferenças em 14 milhões de syncs verificados no Ocarina).

#### 2. Especificação Exata para o Codador
* **Arquivos a editar:**
  - [`src/video_core/buffer_cache/geometry_binding_memo.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/geometry_binding_memo.h) (ou reutilizar `SyncMemo` parametrizado por `NumSlots`)
  - [`src/video_core/buffer_cache/buffer_cache_base.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache_base.h) e [`src/video_core/buffer_cache/buffer_cache.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h)
* **Mecanismo:**
  - Sob a mesma política `geometry_bind_memo=on|verify` (ou estendendo seu escopo para buffers de estágio), instanciar um `StorageSyncMemo` com `NumStages * NUM_STORAGE_BUFFERS` slots (`5 * 16 = 80` slots).
  - Em `SynchronizeAndMarkStorageBinding` (quando `!Settings::IsGPULevelHigh()`):
    - Calcular `slot = stage * NUM_STORAGE_BUFFERS + ssbo_index`.
    - Ler `have_before = memory_tracker.DirtyGenerationSum(sync_addr, sync_size, before)`.
    - Montar `SyncKey key{buffer_id.index, binding_epoch, sync_addr, sync_size, before}`.
    - Se `have_before && storage_sync_memo.Clean(slot, key)`:
      - Em `Mode::On`: pular `SynchronizeBuffer(buffer, sync_addr, sync_size)` e incrementar `sync_hits`!
      - Em `Mode::Verify`: chamar `SynchronizeBuffer` e, se retornar `false` (ou seja, fez upload), incrementar `verify_mismatches` e logar erro.
    - Caso contrário: executar `SynchronizeBuffer`, ler `DirtyGenerationSum` depois (`after`) e, se `AfterSync(have_before, before, have_after, after) == SyncStep::Store`, guardar `storage_sync_memo.Store(slot, key)`.
  - Limpar `storage_sync_memo.Clear()` nos mesmos pontos que `geometry_sync_memo.Clear()`.

---

## LOTE B — Texture Cache no Caminho Quente de `PrepareDraw` (Ponto 3B)

### Item B1 (`TC-M1`): Memo de Descritores Escalares de Textura por Pipeline (`TextureDescriptorMemo`)

#### 1. Problema Verificado no Código
Na base ([`20261120-083545`](file:///home/antigravity/xDarkWindx/Vibeden/ConversaDefinitiva.md#L575)), a preparação de texturas custa **`6,78 ms/quadro`** (`handles` 3,18 ms + `resolve` 1,96 ms + `push images` 1,64 ms). No combo (`render_thread=on`), esse mesmo trabalho consome **~7,5 ms/quadro** na thread `R`.
O log [`20261118-061819`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-18-macros-4d3910d/20261118-061819_Main_custom_4d3910d_ocarina.txt.gz) prova dois fatos simultâneos no Ocarina:
1. **`table draws = 0,0%`:** nenhum draw na sacada usa `CompactTextureTable` (`desc.buffer_source.enabled` ou `desc.count >= 16`). Por isso, o `TryReuseViewBank` / `TryReuseSamplerBank` de [`vk_graphics_pipeline.cpp:1251, 1460`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp#L1460) **nunca roda no Ocarina**!
2. **`Draw coherence with last use of same pipeline: texture handles 81.9%, resolved views/samplers 81.9%`** (e **`92,4%` de hit rate** na janela `W=8` do `DP0`!).

Ou seja: em **81,9% dos draws do Ocarina**, um pipeline lê **exatamente os mesmos handles `(tic, tsc)` do seu último draw**, num momento em que o `TextureCache` não criou, não deletou, não reescalou e não mudou o layout de nenhuma imagem nem moveu os pools TIC/TSC — mas o Vibeden refaz 100% dos lookups (`GetSamplerId`, `FillImageViews`, `VisitImageView`, `CheckFeedbackLoop` e a montagem de cada `VkDescriptorImageInfo` + bits de `RescalingPushConstant` em `PushImageDescriptors`)!

No Fritchii ([`xFritchx/src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp:988-1078`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp#L988-L1078)), `TextureMemoHit` (`EXP32`) guarda por `GraphicsPipeline` os handles, views, samplers, `DescriptorUpdateEntry` e `RescalingPushConstant`, acertando **67,4% a 81,9% dos draws** e reduzindo `handles + resolve + push images` para **0,95 µs/draw**!

#### 2. Especificação Exata para o Codador (Com Política Relaxada/Rápida Padrão e Modo Exato/Verify)
* **Nova política em [`src/core/policy_registry.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/core/policy_registry.h) e [`docs/env-switches.md`](file:///home/antigravity/xDarkWindx/Vibeden/docs/env-switches.md):**
  - Nome: `texture_descriptor_memo=off|on|fast|verify` (padrão no `dev`: **`fast`** — relaxado declarado; `on` — exato com checagem por view/entry; `verify` — executa o caminho completo e compara os `VkDescriptorImageInfo` e `RescalingPushConstant` com o memo, contando qualquer divergência, que deve ser `0`; `off` — desligado).
* **Arquivos a editar:**
  - Novo header puro: `src/video_core/texture_cache/texture_descriptor_memo.h` (com teste unitário em `tests/unit/video_core/test_texture_descriptor_memo.cpp`)
  - [`src/video_core/texture_cache/texture_cache_base.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/texture_cache/texture_cache_base.h) e [`src/video_core/texture_cache/texture_cache.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/texture_cache/texture_cache.h)
  - [`src/video_core/renderer_vulkan/vk_graphics_pipeline.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_graphics_pipeline.h) e [`src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp)
* **Elegibilidade do Pipeline (calculada 1 vez no construtor de `GraphicsPipeline`):**
  - `scalar_texture_memo_eligible = !Spec::has_texture_buffers && !Spec::has_image_buffers && !Spec::has_images && num_textures > 0 && num_textures <= 64 && num_image_elements == num_textures` e nenhum `TextureDescriptor` tem `buffer_source.enabled`, `index_program != ~0U` ou `count >= 16`. (No Ocarina, isso cobre **~100% dos pipelines com textura**!)
* **O que o Memo guarda por `GraphicsPipeline` (`struct ScalarTextureMemo`):**
  - `bool valid{false};`
  - `u64 bank_generation{};` (`texture_cache.BankGeneration()`, que já sobe em toda criação/deleção/reescala/mudança de pool TIC/TSC ou `WriteMemory` de página com imagem/descritor!)
  - `u64 layout_generation{};` (contador no `TextureCache` incrementado sempre que uma imagem muda seu `imageLayout` Vulkan ou precisa de upload por `CpuModified` / sync de alias)
  - `GPUVAddr tic_address{}, tsc_address{};`
  - `u32 tic_limit{}, tsc_limit{};`
  - `bool via_header_index{};`
  - `boost::container::small_vector<std::pair<u32, u32>, 32> handles;` (os pares `(tic, tsc)` lidos dos constant buffers na ordem dos estágios)
  - `boost::container::small_vector<VideoCommon::ImageViewId, 32> view_ids;`
  - `boost::container::small_vector<VideoCommon::SamplerId, 32> sampler_ids;`
  - `boost::container::small_vector<DescriptorUpdateEntry, 32> descriptors;` (os `VkDescriptorImageInfo` prontos de todos os estágios!)
  - `RescalingPushConstant rescaling;` (a máscara de reescala pronta!)
* **Como funciona no Draw (`ConfigureImpl` e `ConfigureSplitImpl`):**
  1. **Passo de leitura rápida dos handles escalares:**
     - Para um pipeline `scalar_texture_memo_eligible`, após `texture_cache.SynchronizeDescriptors(false)`, ler todos os `num_textures` pares `(tic, tsc)` via `read_handle(desc, index)` para um buffer local `current_handles`.
  2. **Checagem de Hit do Memo:**
     - Em **`fast`** (padrão relaxado/rápido): é **Hit** se `memo.valid && memo.bank_generation == texture_cache.BankGeneration() && memo.layout_generation == texture_cache.LayoutGeneration() && memo.via_header_index == via_header_index && memo.handles == current_handles`.
     - Em **`on`** (exato): além da condição de `fast`, verifica para cada `view_id` em `memo.view_ids` se `texture_cache.TextureMemoViewClean(view_id)` (a imagem não está `CpuModified`, não tem alias sujo `Modified` de outro image_id e não é um render target atualmente anexado em `rt_active_mask` / `depth` que mudaria de layout `GENERAL`).
     - *(Nota: se `layout_generation` no `TextureCache` for incrementado sempre que: (a) uma imagem ganha `ImageFlagBits::CpuModified` ou `GpuModified`, (b) `UpdateRenderTargets` muda os targets anexados, ou (c) `PrepareImage` muda layout, então `fast` e `on` coincidem em 99,9% dos casos com custo `O(1)`!)*
  3. **O que o Hit faz (custo quase zero):**
     - **Pula `resolve_sampler` (`GetSamplerId`)!**
     - **Pula `texture_cache.FillImageViews` (`VisitImageView`, `PrepareImage`)!**
     - **Em `PushImageDescriptors` de cada estágio:** em vez de consultar o `TextureCache` e montar `VkDescriptorImageInfo` e `rescaling`, apenas **copia com `std::memcpy` a fatia do estágio de `memo.descriptors` direto para o ponteiro da `guest_descriptor_queue`** (ou `stage_writer` em `ConfigureSplitImpl`) e copia `rescaling = memo.rescaling`!
     - Para `CheckFeedbackLoop`: passa `memo.view_ids` (que já sai em `O(1)` na linha 500 de `texture_cache.h` se `render_targets_serial` e `texture_bindings_serial` não mudaram!).
  4. **O que o Miss faz:**
     - Executa `resolve_sampler`, `FillImageViews` e `PushImageDescriptors` normalmente.
     - Se `texture_cache.BankGeneration()` não mudou durante o `FillImageViews` (nenhuma imagem foi criada/deletada/reescalada no meio do resolve), grava `memo.handles`, `memo.view_ids`, `memo.sampler_ids`, `memo.descriptors` (lidos do buffer recém-escrito na `guest_descriptor_queue`), `memo.rescaling`, `memo.bank_generation` e `memo.layout_generation`, marcando `memo.valid = true`.

---

## LOTE C — Anel (`other busy` ~11 ms), Paralelismo `Front ‖ E ‖ R` e `TurboMode` (Pontos 1, 2 e 4)

### Item C1 (`RING-P1`): Empacotamento de Escritas de Estado em Blocos `Kind::Pairs` no Anel e Deduplicação de Compute na Front

#### 1. Problema Verificado no Código
No log [`20261118-061819`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-18-macros-4d3910d/20261118-061819_Main_custom_4d3910d_ocarina.txt.gz), a `GPUBack` gasta **`10,7 a 11,4 ms/quadro` em `other busy`** (e `21,66%` do seu tempo de CPU apenas em `BackLoopImpl` + `Execute`).
Por quê?
1. A Front envia **1.770.102 entradas `MacroWrite` (`Kind::Method | Direct`) por segundo** + **503.597 entradas `Method` por segundo** individualmente (1 entrada de 64 bits no anel por palavra).
2. Em [`GpuSplit::Execute` (`src/video_core/gpu_split.cpp:541-559`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/gpu_split.cpp#L541-L559), **toda entrada `Direct` (1,77 milhão/s!)** chama `ConsumeSinkTimed(engine, *system)` (que lê `BackStats::Enabled()` e testa `engine->method_sink.empty()`), instancia `MacroWriteScope`, chama `RingShortcuts::RouteQuietMacroWrite` e despacha 1 registrador por vez.
3. No `KeplerCompute` ([`src/video_core/engines/kepler_compute.cpp:502-532, 655-668`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/engines/kepler_compute.cpp#L502-L532)), a Front já mantém `FrontState::registers`, mas **envia 100% das escritas de registradores para a Back** (**309.268 macro writes/s = 9,3% do tempo de relógio**!), mesmo quando o registrador não é executável e o valor escrito é **idêntico** ao que já estava em `fs.registers[method]`! No Fritchii ([`xFritchx/src/video_core/gpu_split.h:182-195, 490-511`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/gpu_split.h#L182-L195)), `EDEN_NX2_COMPUTE_SINK=1` descarta **386.195 escritas repetidas/s** na Front e empacota o resto em blocos `Kind::Pairs` (`EDEN_NX2_RING_PAIRS=1`, `EDEN_NX2_MACRO_SINK=1`).

#### 2. Especificação Exata para o Codador
* **Política:** estender `ring_shortcuts=on` (ou nova política `ring_batching=off|on|verify`, padrão **`on`** no `dev`).
* **Arquivos a editar:**
  - [`src/video_core/gpu_split.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/gpu_split.h) e [`src/video_core/gpu_split.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/gpu_split.cpp)
  - [`src/video_core/engines/engine_interface.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/engines/engine_interface.h)
  - [`src/video_core/engines/maxwell_3d.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/engines/maxwell_3d.h) e [`src/video_core/engines/maxwell_3d.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/engines/maxwell_3d.cpp)
  - [`src/video_core/engines/kepler_compute.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/engines/kepler_compute.h) e [`src/video_core/engines/kepler_compute.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/engines/kepler_compute.cpp)
* **Mudança 1 — Entrada `Kind::Pairs` no `GpuSplit`:**
  - Adicionar `Kind::Pairs` ao enum `GpuSplit::Kind` ([`gpu_split.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/gpu_split.h)).
  - Adicionar `u64* pairs_header{nullptr}; u32 pairs_count{0}; static constexpr u32 MaxPairs = 256;` no estado da Front em `GpuSplit`.
  - Sempre que `Reserve`, `Publish`, `SelectEngine` (quando muda de engine) ou `Drain` for chamado, fechar o bloco atual (`pairs_header = nullptr; pairs_count = 0;`).
  - Método `GpuSplit::PairWrite(Tegra::Engines::EngineInterface* engine, u32 method, u32 argument, bool from_macro)`:
    - Empacota `const u64 pair = u64{method & 0xffff} | (from_macro ? (u64{1} << 16) : 0) | (u64{argument} << 32);`.
    - Se `pairs_header != nullptr && engine == front_engine && (write_position & RingMask) != 0 && pairs_count < MaxPairs && write_position + 1 - consumed_cache <= RingWords`:
      - Escreve `ring[write_position & RingMask] = pair;`, incrementa `pairs_count`, atualiza o cabeçalho `*pairs_header = static_cast<u64>(Kind::Pairs) | (u64{pairs_count} << 32);` e chama `Commit(1)`.
    - Caso contrário, reserva 2 palavras (`Reserve(2)`), escreve `entry[0] = static_cast<u64>(Kind::Pairs) | (u64{1} << 32); entry[1] = pair;`, abre `pairs_header = entry; pairs_count = 1;` e chama `Commit(2)`.
  - Em `GpuSplit::MacroWrite`: quando `quiet == true` (registrador 3D não-executável, ~1,46M/s!) e `ring_batching` está ativo, chamar `PairWrite(engine, method, argument, true)` em vez de criar uma entrada `Kind::Method | Direct` isolada!
  - Em `GpuSplit::Method`: quando `!engine->execution_mask[method]` e `segment == nullptr`, chamar `PairWrite(engine, method, argument, false)`!
  - Em `GpuSplit::Execute` (`case Kind::Pairs:`):
    - Chama `ConsumeSinkTimed(back_engine, *system)` **uma única vez para o bloco inteiro**, e depois `back_engine->ApplyPairs(*system, entry + 1, count)`!
    - Em `Maxwell3D::ApplyPairs`: laço fechado aplicando `ApplyQuietMacroWrite(method, value)` (se `from_macro`) ou `ProcessDirtyRegisters(method, value)`!
* **Mudança 2 — Deduplicação e `PairWrite` para Registradores Planos do `KeplerCompute` (`COMPUTE_SINK`):**
  - Em `KeplerCompute`: definir `std::bitset<0xe00> native_plain_methods` no construtor (todos `true`, exceto `0x45, 0x46, 0x47, 0x48, 0x5a, 0xae, 0xaf, 0xb0, 0xc6..0x108, 0x6c3, exec_upload, data_upload, launch`).
  - Em `KeplerCompute::FrontState`: adicionar `std::bitset<0xe00> known_plain{}` (zerado em `EnterFront` e quando o canal muda).
  - Em `KeplerCompute::FrontCallMethod` e `FrontRunMacro` (`emit`): quando `method < 0xe00 && native_plain_methods[method]`:
    - Se `fs.known_plain[method] && fs.registers[method] == argument`: **descartar a escrita na Front (não enviar nada ao anel!)** e incrementar contador `compute_same_dropped`!
    - Caso contrário: atualizar `fs.registers[method] = argument; fs.known_plain[method] = true;` e enviar via `split.PairWrite(this, method, argument, true)`!
    - Em `KeplerCompute::ApplyPairs`: laço simples gravando `native_registers[method] = value; if (method < Regs::NUM_REGS) regs.reg_array[method] = value;`.

---

### Item C2 (`KC-U1`): Caminho Rápido para Uploads Inline de Compute (`KeplerCompute` QMD / Constantes) Sem Lock de `TextureCache`

#### 1. Problema Verificado no Código
No perfil de CPU da sacada ([`132327`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-15-perfis-dbbc07c/perfil-cpu-20261115-132327_Main_custom_dbbc07c_ocarina.json.gz)), `KeplerCompute::CallMethod` consome **14,58% da `GPUBack`**, sendo **6,82% apenas em `RasterizerVulkan::AccelerateInlineToMemory`** (contra **2,09%** no Fritchii v5.8.4!).
Por quê? Porque no Ocarina há ~3.000 dispatches/s (QMDs inline de 256 bytes em `method == 0x107` e uploads de constantes de compute via `exec_upload` / `data_upload`). Cada um chama [`RasterizerVulkan::AccelerateInlineToMemory`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L3538-L3660), que:
1. Sob `render_thread=on`, chama `CatchUpRender(CatchUpSite::InlineToMemory)` se qualquer página não tiver o bit `QuietPages` (**1.920 stalls/s = 11,4 ms/s de sleep de `E`** no log da Rodada 13!).
2. Toma `buffer_cache.mutex`, chama `buffer_cache.InlineMemory`, chama `query_cache.InvalidateRegion`, depois **toma `texture_cache.mutex` e chama `texture_cache.WriteMemory`** e `pipeline_cache.InvalidateRegion`!
No Fritchii ([`nx2_debug_control.h:392`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/nx2_debug_control.h#L392), `EXP29=6`), uploads nativos de compute e QMDs de 256 bytes nunca são texturas nem shaders: escrever os bytes na memória do guest + `buffer_cache` sem bloquear `R` e sem tomar `texture_cache.mutex` corta ~4,7% da `GPUBack`!

#### 2. Especificação Exata para o Codador
* **Política:** `compute_inline_writes=exact|buffer-only` (padrão no `dev`: **`buffer-only`**, relaxado declarado com contador e modo no log; `exact` chama `AccelerateInlineToMemory` completo).
* **Arquivos a editar:**
  - [`src/core/policy_registry.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/core/policy_registry.h) e [`docs/env-switches.md`](file:///home/antigravity/xDarkWindx/Vibeden/docs/env-switches.md)
  - [`src/video_core/renderer_vulkan/vk_rasterizer.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp) (`AccelerateInlineToMemory` / `GuardStreamWrite`)
* **Mecanismo:**
  1. **Guarda com `RenderPages` sob `render_thread=on` (`PD2-E5-I1` ampliado):**
     - Em [`RasterizerVulkan::AccelerateInlineToMemory`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L3538-L3660), sob `render_thread=on`, **não chamar `CatchUpRender(InlineToMemory)`** quando as páginas do destino `[cpu_addr, cpu_addr + copy_size)` **não intersectam o conjunto de páginas que `R` lê** (`!posted_draws->marks.AnyImage(*cpu_addr, copy_size) && !posted_draws->marks.AnyPool(*cpu_addr, copy_size)`), mesmo que o bit `QuietPages` não esteja setado (porque páginas de QMD/UBO têm buffers registrados no `BufferCache` — que pertencem a `E`, não a `R`!).
  2. **Pular `texture_cache.mutex` quando nenhuma imagem existe nas páginas:**
     - Quando `compute_inline_writes=buffer-only` (ou, de forma **100% exata para qualquer upload inline**, consultando um bitmap lock-free de páginas com imagem registrada no `TextureCache` / `posted_draws->marks.AnyImage`): se a página não contém nenhuma imagem do `TextureCache`, pular o bloco `{ std::scoped_lock lock_texture{texture_cache.mutex}; texture_cache.WriteMemory(*cpu_addr, copy_size); }`!

---

### Item C3 (`LW-C1`): Cópia Proativa de Páginas de Command List Após Compute Dispatch Sem `runtime.Finish()` Síncrono

#### 1. Problema Verificado no Código
No perfil de CPU da sacada ([`132327`](file:///home/antigravity/xDarkWindx/Vibeden/docs/logs/2026-11-15-perfis-dbbc07c/perfil-cpu-20261115-132327_Main_custom_dbbc07c_ocarina.json.gz)) e nos logs (`224731`), a Front (`GPU`) gasta **8,18% de todo o seu tempo de CPU (80,5 ms/s = ~3,7 ms/quadro, 186,7 vezes/s)** bloqueada dentro de `Scheduler::Finish()` chamado por [`RasterizerVulkan::TakeGpuWrittenListSnapshot`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L2847) -> [`BufferCache::SnapshotGpuWrittenLists`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L2515) -> [`BufferCache::DownloadMemory`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h#L1514).
Cada `runtime.Finish()` submete o command buffer aberto e **bloqueia até a GPU terminar todos os draws 3D e dispatches já gravados**, enquanto a `GPUBack` fica 100% parada (porque a Front drenou o split antes de chamar `TakeGpuWrittenListSnapshot`!).
No Fritchii ([`xFritchx/src/video_core/buffer_cache/buffer_cache.h:3288-3420`](file:///home/antigravity/xDarkWindx/xFritchx/src/video_core/buffer_cache/buffer_cache.h#L3288-L3420)), `Nx2CopyListPages` grava um `vkCmdCopyBuffer` das páginas de lista conhecidas que o compute dispatch acabou de tocar para um staging buffer persistente **no fim do próprio dispatch**, dá flush (`scheduler.Flush()`) e anota o `copy_tick` da página. Quando a Front chega no corte, ela espera apenas `scheduler.Wait(max_copy_tick)` — **zero `runtime.Finish()`, e sem esperar os draws 3D que vieram depois daquele compute dispatch**!

#### 2. Especificação Exata para o Codador
* **Arquivos a editar:**
  - [`src/video_core/buffer_cache/buffer_cache.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/buffer_cache.h) (`MarkWrittenBuffer` / `FlushStorageWrites` / `SnapshotGpuWrittenLists` / `ReadGpuWrittenList`)
  - [`src/video_core/buffer_cache/gpu_written_list_registry.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/buffer_cache/gpu_written_list_registry.h)
* **Mecanismo:**
  1. Ao fim de um compute dispatch (`FlushStorageWrites` ou `RasterizerVulkan::DispatchCompute`), se algum storage buffer escrito pelo dispatch intersectou páginas já registradas como `KnownListPages` em `gpu_written_registry.MeetsListPages(device_addr, size)`:
     - Gravar imediatamente o `CopyBuffer` apenas daqueles intervalos sujos em `KnownListPages` para um staging buffer de leitura (`PendingListDownload{tick, staging, copies}`) e chamar `scheduler.Flush()`, guardando o `tick = scheduler.CurrentTick() - 1`!
  2. Quando `SnapshotGpuWrittenLists` ou `ReadGpuWrittenList` rodar após o corte:
     - Se todas as páginas de lista sujas já estão cobertas por `PendingListDownload`s enfileirados, chamar apenas **`runtime.Wait(max_list_copy_tick)`** (que espera apenas o command buffer do compute dispatch terminar, **normalmente já concluído na GPU enquanto os draws 3D seguintes eram preparados na CPU!**) e copiar os bytes do `staging` para a memória do guest, limpando a sujidade — **sem chamar `runtime.Finish()`**!
     - Só cair no `DownloadMemory` -> `runtime.Finish()` clássico se houver uma página de lista nova que ainda não estava em `KnownListPages` no momento do dispatch (1ª vez que a página é vista na sessão).

---

### Item C4 (`RT-M1` + `PD2-E5-G1/I2/S2` + `TM-1`): Destravar `render_thread=on` (`E ‖ R` Sem Overhead de 11,6 ms/f) e Throttle no `TurboMode`

#### 1. Problema Verificado no Código (Cruzado com [`docs/draw-path-plan.md` 32.35–32.36](file:///home/antigravity/xDarkWindx/Vibeden/docs/draw-path-plan.md#L392-L481))
Na medição de `32.32` / `32.35` (`20261120-112520`), sob `render_thread=on`, `R` assume `13,7 ms/f` (e fica `65,4%` ocioso), mas `E` só cai de `32,6 ms` para `30,5 ms/f` porque o caminho `render_thread=on` injeta **`~11,6 ms/quadro` de overhead e esperas em `E`** por quatro causas exatas no código, além do `TurboMode`:
1. **`stream writes: ahead of R 381.066/s` (`15.200/quadro`, `0/s` colisões) em [`RasterizerVulkan::GuardStreamWrite` (`vk_rasterizer.cpp:1456-1508`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L1456-L1508):** cada escrita de 4–64 bytes em constant buffer faz **duas traduções `GpuToCpuAddress`** (uma no `for_each_range` de `hit` e outra no `for_each_range` de `StampWrite`) e chama `pipeline_cache.AnyEntryOnPages(range)` mesmo quando a página já tem o bit `QuietPages::AllQuiet`!
2. **`memory invalidate 1.920/s` (`11,4 ms/s` de `park sleep`, 78% do total) em [`RasterizerVulkan::InvalidateGPUCache` (`vk_rasterizer.cpp:3278-3281`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L3278-L3281):** chama `CatchUpRender(CatchUpSite::MemoryInvalidate)` incondicionalmente na entrada, mesmo quando `cached_writes.empty()` em `GPU::Impl::InvalidateGPUCache()` (`gpu.cpp:221`).
3. **`run on E for samples room 1.769/s` (`query 1.761/s`, `3,0 ms/s` de `park sleep`) em [`SamplesPostBudget::TryReserveQuery` (`render_view.h:1045-1052`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/render_view.h#L1045-L1052):** decrementa `--room.packets` em **todo report** (esgotando `MaxPackets = 64` a cada 63 reports, quando na verdade um packet só é consumido quando o `tail` de `MaxReports = 256` ou `MaxSlices = 256` enche e sela!).
4. **Mesh draws emprestados (`1.258/s` = `~55 por quadro`, `1,39 ms/f` de `Park` em `E`) em [`RasterizerVulkan::TryPostDraw` (`vk_rasterizer.cpp:1578, 1962`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L1578):** todo pipeline com `IsMeshPipeline() == true` é recusado por `TryPostDraw` (`LendReason::Mesh`) e cai em `LendDraw`, forçando `CatchUpRender(CatchUpSite::LendDraw)`. Porém, `ConfigureSplitImpl` ([`vk_graphics_pipeline.cpp:1608`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp#L1608)) já trata `const bool geometry{!is_mesh_pipeline};`, e `PlayDraw` ([`vk_rasterizer.cpp:1962-1972`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L1962-L1972)) só precisa chamar `cmdbuf.DrawMeshTasksEXT(groups, 1, 1)` quando o slot for mesh!
5. **`TurboMode::Run` sem `sleep_for` ([`src/video_core/renderer_vulkan/vk_turbo_mode.cpp:196-233`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_turbo_mode.cpp#L196-L233)):** quando `force_max_clock=true` está ativo, roda um loop infinito sem pausa (`FillBuffer(2 MiB)` + `Dispatch(64,64,1)` + `QueueSubmit` + `fence.Wait()`), gastando ~20% de um núcleo físico e ~140 submits/quadro no WDDM.

#### 2. Especificação Exata para o Codador
* **Arquivos a editar:**
  - [`src/video_core/renderer_vulkan/vk_rasterizer.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp) (`GuardStreamWrite`, `InvalidateGPUCache`, `PostedSlot`, `TryPostDraw`, `PlayDraw`)
  - [`src/video_core/gpu.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/gpu.cpp) (`GPU::Impl::InvalidateGPUCache`)
  - [`src/video_core/render_view.h`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/render_view.h) (`SamplesPostBudget`, `Classify`)
  - [`src/video_core/renderer_vulkan/vk_turbo_mode.cpp`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_turbo_mode.cpp)
* **Mudança 1 — Fast-path de 1 Página + `QuietPages` em `GuardStreamWrite` (`PD2-E5-G1` de `draw-path-plan.md` 32.36):**
  - Em [`RasterizerVulkan::GuardStreamWrite` (`vk_rasterizer.cpp:1456-1508`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L1456-L1508), quando `(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE` (99,9% das escritas):
    1. Ler `generation_before = memory.CommandMapGeneration()`, chamar `posted.RefreshPools(memory)` e traduzir `device_address = memory.GpuToCpuAddress(address)` **uma única vez**. Se `!device_address`, retornar.
    2. Testar `bool hit = posted.marks.AnyPostedUse(*device_address, size);`.
    3. Se `!hit`, só consultar `pipeline_cache.AnyEntryOnPages` se `quiet_pages == nullptr || !quiet_pages->AllQuiet(*device_address, size) || pipeline_cache.HasPendingRemovals()` (página `AllQuiet` sem remoção pendente já garante zero shader entry nela!).
    4. Conferir `RP::GuardStable(generation_before, memory.CommandMapGeneration())`; se estável e `!hit`, chamar `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` direto com o `*device_address` já traduzido (elimina a 2ª tradução e o lookup de `pipeline_cache` nas 381k/s chamadas!).
* **Mudança 2 — `InvalidateGPUCache` Sem `CatchUpRender` Vazio (`PD2-E5-I2` de `draw-path-plan.md` 32.36):**
  - Remover `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate);` da entrada de [`RasterizerVulkan::InvalidateGPUCache()` (`vk_rasterizer.cpp:3279`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L3279) e fazer `CatchUpRender(CatchUpSite::MemoryInvalidate)` dentro de `OnCacheInvalidationBatch` / `InnerInvalidation` apenas quando `cached_writes` não está vazio (`!sequences.empty()`).
* **Mudança 3 — `SamplesPostBudget` com Rollover de `tail` (`PD2-E5-S2` de `draw-path-plan.md` 32.36):**
  - Em [`SamplesPostBudget` (`render_view.h:1026-1075`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/render_view.h#L1026-L1075):
    - `TryReserveQuery()` consome apenas `room.reports` enquanto `room.reports > Margin`; quando `room.reports <= Margin` (rollover do tail), consome `1` de `room.packets` (se `room.packets > Margin`) e reabastece `room.slices = MaxSlices`, `room.reports = MaxReports - 1`.
    - `TryReserveStep()` e `TryReserveReset()` consomem `room.slices` (e `bank_slots` em `Step`); quando `room.slices <= Margin`, consomem `1` de `room.packets` (se `room.packets > Margin`) e reabastecem `room.slices = MaxSlices - 1`, `room.reports = MaxReports`.
* **Mudança 4 — Postar Mesh Draws em `TryPostDraw` e `PlayDraw` (`RT-M1`):**
  - Em `RasterizerVulkan::PostedSlot` ([`vk_rasterizer.cpp:476-496`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L476-L496)): adicionar `bool is_mesh{false}; u32 mesh_groups{0};`.
  - Em [`RenderView::Classify` (`render_view.h`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/render_view.h): permitir `facts.mesh == true` em draws postados (`LendReason::Posted`).
  - Em `TryPostDraw` ([`vk_rasterizer.cpp:1577-1642`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L1577-L1642)): quando `pipeline->IsMeshPipeline()` for verdadeiro:
    - Calcular `mesh_launch = VideoCommon::MeshDraw::LaunchOf(...)` e `CheckDraw(device.MeshLimits(), mesh_draw)` em `E` (como nas [`linhas 1128-1160`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L1128-L1160)). Se recusado, registrar recusa e retornar `true`.
    - Caso aceito: preencher `slot.is_mesh = true; slot.mesh_groups = mesh_launch.groups;` (e não chamar `MakeDrawParams`), rodar a metade `EHalf` de `ConfigureSplitImpl` e postar o slot para `R`!
  - Em `PlayDraw` ([`vk_rasterizer.cpp:1962-1972`](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_rasterizer.cpp#L1962-L1972)): se `slot.is_mesh`, gravar `scheduler.Record([groups = slot.mesh_groups](vk::CommandBuffer cmdbuf) { cmdbuf.DrawMeshTasksEXT(groups, 1, 1); });`!
* **Mudança 5 — Throttle no `TurboMode::Run` (`TM-1`):**
  - Em [`TurboMode::Run` (`src/video_core/renderer_vulkan/vk_turbo_mode.cpp:226-233`)](file:///home/antigravity/xDarkWindx/Vibeden/src/video_core/renderer_vulkan/vk_turbo_mode.cpp#L226-L233):
    - Reduzir o trabalho por iteração e adicionar `std::this_thread::sleep_for(std::chrono::milliseconds{2});` ao final de cada iteração do loop, reduzindo os submits espúrios de ~3.500/s para ~500/s e o uso de CPU de ~20% de um núcleo para `< 0,2%`.

---

## 5. Relação com o Desenho `32.36` (`docs/draw-path-plan.md`) e Verificação Exigida do Codador

* **Como este desenho se integra ao `32.36`:**
  - Os itens `PD2-E5-G1`, `PD2-E5-I2` e `PD2-E5-S2` de [`docs/draw-path-plan.md` 32.36](file:///home/antigravity/xDarkWindx/Vibeden/docs/draw-path-plan.md#L407-L481) estão **integralmente preservados e incorporados no Item C4** acima.
  - Em vez de apenas desligar o `BC-U1` (`BC-U1-R` em `32.36`), o **Item A1 (`BC-U1-Fix`) + Item A2 (`BC-NB1`)** corrige a causa raiz da regressão de `+1,90 ms/f` (o estouro de L2 de 2,46 MiB da tabela 2-way `NumHashed`, a leitura de `scratch` antes de testar `IsBypassed`, o reset prematuro de `miss_streak` e os `2,31 binds/draw` de `64 KiB` / bone palettes de `7–13 KiB`), transformando a regressão de `+1,90 ms/f` num ganho líquido de **`-2,5 a -3,5 ms/f`** já na Base!

### 5.1. Na Nuvem (Antes de Cada Push)
1. **Harnesses unitários (`tools/README.md`):**
   - `frame-stats-harness` / `test_uniform_stream_reuse` (com mutação temporária provando que o teste de histerese de `miss_streak`, fast-path `IsBypassed` antes da leitura e `UBO_KEEP` por `dirty_sum` falha sem o código novo).
   - `test_geometry_binding_memo` (cobrindo `StorageSyncMemo` e `UniformSyncMemo`).
   - `test_texture_descriptor_memo` (novo harness puro cobrindo Hit, Miss, invalidação por `BankGeneration`, `LayoutGeneration`, mudança de `(tic, tsc)` e `Verify`).
   - `frame-stats-harness` para `NeedShaderPageCheck`, rollover de `SamplesPostBudget`, `Kind::Pairs`, deduplicação de registradores planos de compute e classificação de mesh draw como `Posted`.
2. **Verificadores obrigatórios:**
   - `sh tools/msvc-check/run.sh <base>` com `0` achados.
   - `python3 -I tools/docs-check/docs_check.py --check` e `--commits <base>..HEAD` com `0` problemas.
   - `python3 -I tools/code-index/code_index.py --check` com `0` problemas (atualizando `docs/code-index.md` no commit que criar `texture_descriptor_memo.h`).

### 5.2. Critérios de Aceitação no Windows (Sacada do Ocarina, `0400486024DEC000`)
1. **Após o Lote A (`BC-U1-Fix` + `BC-NB1` + `BC-S1`):**
   - `verify_mismatches == 0` em `Uniform stream reuse` (sem ler memória Write-Combined no `verify`: comparar com a cópia em RAM da tabela!) e `Geometry/Stage bind memo`.
   - Span `stage buffers` + `storage bind` em `EDEN_BACK_THREAD_STATS=1` caindo de **`6,48 ms/f` (Lote 2) / `4,78 ms/f` (Base) para `< 1,8 ms/f`**.
   - `GPUBack busy` na Base+`pin` caindo de **`32,6 ms` para `~27–28 ms/f` (~28–30 FPS na Base)**.
2. **Após o Lote B (`TC-M1` Scalar Texture Descriptor Memo):**
   - `verify_mismatches == 0` em `texture_descriptor_memo=verify`.
   - Hit rate de `texture_descriptor_memo` na sacada **`>= 65%`** (alvo esperado: `70%–82%`).
   - Soma dos spans `handles + resolve + push images` caindo de **`6,78 ms/f` para `< 2,5 ms/f`**.
   - `GPUBack busy` na Base+`pin` caindo para **`~22–23 ms/f` (~35–38 FPS na Base)**.
3. **Após o Lote C (`RING-P1` + `KC-U1` + `LW-C1` + `RT-M1` + `PD2-E5-G1/I2/S2` + `TM-1`):**
   - `other busy` na `GPUBack` caindo de **`10,7–11,4 ms/f` para `< 6,0 ms/f`**.
   - `Finish` na linha `Back thread waits` caindo de **`~180/s` (`~70–80 ms/s`) para `< 20/s`**.
   - Sob `render_thread=on`: `lent by reason: mesh` caindo a **`0/s`**, `memory invalidate` `< 200/s`, `run on E for samples room` `< 200/s`, `E caught R up` total **`< 800/s`**, e FPS na sacada atingindo **`42–52+ FPS`** com imagem idêntica à referência.

