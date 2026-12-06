# Handoff da Rodada de Otimização — Vibeden (Ocarina & Fire Emblem)

Arquivo de passagem entre sessões (`AGENTS.md` §10; apagar com `git rm` ao encerrar a rodada).
Atualizado: 2026-12-06 · Alvo: Windows MSVC x64, Ryzen 7 5700X (8C/16T Zen 3), RTX 5060 Ti 16 GB.
Metas do usuário: **FE ≥ 40 FPS** (atingida: `41,3–41,6 FPS`), **Ocarina ≥ 50 FPS** (atual: `39,8–40,3 FPS` parado na sacada; `41–54 FPS` andando), mantendo **100% de fidelidade visual** (verificada em print estático + 2 prints com câmera em movimento ao fim de cada lote) e **zero `if` por jogo** (`AGENTS.md` §4).

---

## 1. Estado Atual do Repositório e Deploy

- **Branch:** `dev`
- **Commits desta rodada na `dev`** (todas as Waves 1b → 5A validadas visualmente e commitadas; build atual implantado em `E:\EmuRoms\Emuladores\Vibeden\vibeden.exe`):
  - `619ab398` — Baseline inicial da rodada
  - `3c88b753` — Wave 1b (`Event::WaitFor` MWAITX, `RequestRenderpass clear_variant`, `SpinRecursiveMutex`, `Protect` lock-free, `QuadLUT` async, ASTC batching, áudio)
  - `5531e8c5` — Wave 2 (suíte de otimizações JIT Dynarmic A64→x64 do Fritchii v6.5)
  - `fd5128a4` — Wave 3 (`RangeSet` flat, `UsageTracker` esparso, vertex input compacto, `OCCL_LEAN`, pool de `VkImage`)
  - `3456ee2c` — Wave 4A (anel `RenderThread` 256 slots, pool uniform 2048 slots, cache L1 de stream-write)
  - `f92e0092` — Wave 4B (`vk_side_queue.{h,cpp}` para readbacks assíncronos fora da fila principal, mesh indirect draws async, handles zero-pad, yield rápido)
  - `7a45ba46` — Wave 4C (`bsdsocket` deferido, `TZCNT` priority queue no kernel, `KSpinLock` no núcleo, `MWAITX` em spins, lock-free core 5)
  - `d45aa989` — Wave 4D–4F-v2 (`HandleSnap` com bitmap atômico exato 1-bit/página, `EXP107` inline CB equal-write skip, `EXP108` `MarkRegionAsWrittenTracked`, TLB lock-free big-page + `ContiguousRunCache<512>`, `BufferWriteStates` O(6), fingerprint XOR de pipeline, `Maxwell3D::DirtyState` empacotado, defaults `posted_buffer_ops=on` e `posted_fence=on`)
  - **Wave 5A (commitada logo após `d45aa989`, compilada em `1,3 min`, implantada e testada na tela visível do usuário sem artefatos):**
    - `src/common/windows/timer_resolution.{h,cpp}`, `src/core/core_timing.{h,cpp}`, `src/core/hle/kernel/k_hardware_timer.cpp` (timer Windows `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` + spin preciso `EXP75` com teto 20% CPU)
    - `src/video_core/renderer_vulkan/vk_scheduler.{h,cpp}`, `src/video_core/texture_cache/texture_cache{,_base}.h`, `src/video_core/renderer_vulkan/vk_graphics_pipeline.{h,cpp}`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp` (`DeferFragmentBarrier` + `SamplesRenderTarget` com suporte a `FeedbackBank` e `has_shader_stores` estático)
    - `src/video_core/buffer_cache/buffer_cache.h` (`EXP112`: read-back contíguo GPU-modified até 256 KiB na mesma viagem)
    - `src/video_core/engines/puller.cpp`, `src/video_core/query_cache/query_cache.h` (skip em `Puller::FenceOperation::Acquire` se syncpoint já pronto + log `[ForcedWaitCaller]`)
- **Arquivos pré-existentes no working tree (NÃO reverter nem commitar sem pedido):**
  - Modificados (1 linha `#include "video_core/gpu_thread_placement.h"` cada): `src/video_core/fence_manager.h`, `src/video_core/renderer_vulkan/vk_present_manager.cpp`.
  - Untracked: `build-step.sh`, `tools/windows/README vibeden.md`, `tools/windows/clang-build.txt`, `tools/windows/vibeden.recent.txt`.

---

## 2. Evolução de Desempenho Medida

| Marco | Ocarina (sacada parado) | Ocarina `GPUBack` trabalho / quadro | Ocarina `1% low` | FE (praça parado) | FE `1% low` |
| --- | ---: | ---: | ---: | ---: | ---: |
| Âncora `docs/status.md` (desktop visível, 05/12) | `35,2 FPS` (`28,4 ms`) | — | `27,0 FPS` | `32,2 FPS` (`31,0 ms`) | `23,3 FPS` |
| Baseline `619ab398` (início da sessão) | `35,90 FPS` (`27,8 ms`) | — | — | `33,38 FPS` (`29,9 ms`) | — |
| Wave 1b `3c88b753` | `37,47 FPS` | — | — | `33,94 FPS` | — |
| Wave 2 `5531e8c5` (JIT Dynarmic) | `37,65 FPS` | — | — | `37,46 FPS` | — |
| Wave 3 `fd5128a4` | `39,42 FPS` | — | — | `38,20 FPS` | — |
| Wave 4B `f92e0092` (`SideQueue`) | `39,42 FPS` | — | — | `41,03 FPS` | — |
| Wave 4C `7a45ba46` | `39,87 FPS` (`25,1 ms`) | `20,3 ms` (`90,2%` WPR) | `32,5 FPS` | `40,94 FPS` (`24,4 ms`) | `31,4 FPS` |
| Wave 4F-v2 `d45aa989` (benchmark limpo) | **`40,34 FPS`** (`24,8 ms`) | **`18,4 ms`** (`83,4%` WPR) | **`33,2 FPS`** | **`41,61 FPS`** (`24,0 ms`) | **`33,1 FPS`** |
| Wave 5A (desktop visível do usuário, `145750`/`150239`) | `39,76 FPS` parado / `41–54 FPS` andando | **`18,3 ms`** (`72,6%` trabalho) | `28,7 FPS` (110s) | **`41,3 FPS`** parado / `42–56 FPS` andando | `24,0 FPS` (1 pico >100 ms) |

**Confiabilidade das métricas verificada:**
- Nosso benchmark em desktop isolado `exebox` bate em **0,3–0,7 FPS** com o desktop visível real do usuário (`40,34` vs `39,76 FPS` no Ocarina; `41,61` vs `41,3 FPS` no FE).
- `play` (sem `EDEN_BACK_THREAD_STATS`) marcou `39,7 FPS` vs `40,3 FPS` em `medio` — as estatísticas `medio` não distorcem o teto.

---

## 3. O que Funcionou (Mantido no Código)

1. **JIT Dynarmic A64→x64 (Wave 2, `5531e8c5`):** `EDEN_JIT_SHARED=1` (cache único 512 MiB), `EDEN_JIT_STATE_REFS=1`, `EDEN_JIT_CHAIN=6`, `EDEN_JIT_FAR_CODE=1`, `EDEN_JIT_NO_FRAME_POINTER=1`, `FRITCHII_JIT_PIN=1`, `EDEN_JIT_INDIRECT_CACHE=2`, `EDEN_JIT_SHARED_FASTMEM_MARKS=1`, `EDEN_JIT_FLAG_BRANCH=2`, `EDEN_JIT_INLINE_CNTPCT=1`, `EDEN_JIT_CHEAP_BARRIERS=1` (`fritchii_cheap_barriers.h`). Grande salto no FE (`33,9 → 37,5 FPS`).
2. **`SideQueue` para readbacks em fila Vulkan separada (Wave 4B, `f92e0092`):** `src/video_core/renderer_vulkan/vk_side_queue.{h,cpp}`, `EDEN_READ_SIDE_COPY=1` (padrão). Ativo no Ocarina (`side=447`, `verify_mismatches=0`) e impulsionou FE de `37,6 → 41,03 FPS`.
3. **Otimizações de `GPUBack` da Wave 4D–4F-v2 (`d45aa989`) — derrubaram trabalho puro da `GPUBack` de `20,3 → 18,4 ms/fr` (`-1,9 ms/fr`, `-6,8%` WPR) e `GPURender` `-3,5%`:**
   - **HandleSnap zero-copy com bitmap atômico exato 1-bit/página (512 KiB)** + `SharedBlockBytes` (`make_unique_for_overwrite`) + flag `has_shared_blocks` (`render_view.h`, `buffer_cache_base.h`, `buffer_cache.h`, `vk_graphics_pipeline.cpp`, `EDEN_HANDLE_SNAP=1`): cortou `memcpy_avx_ermsb_amd` de `5,13% → 2,94%`, `memset` caiu a `0,00%`.
   - **`EXP107` Inline CB Equal-Write Skip** (`memory_manager.cpp`, `vk_rasterizer.{h,cpp}`, `EDEN_CB_EQUAL_SKIP=1`): pula **57,4–58,3%** de todas as escritas inline em CB (`45M` puladas, `stream writes ahead of R` caiu de `778k/s → 331k/s`).
   - **`EXP108` `MarkRegionAsWrittenTracked`** (`word_manager.h`, `memory_tracker_base.h`, `buffer_cache{,_base}.h`, `vk_rasterizer.cpp`, `EDEN_WRITTEN_TRACKED=1`): mantém 51% das escritas do engine rastreadas e **zerou `HalpInterruptSendIpi` TLB shootdowns na `GPURender`** (`0,28% → 0,00%`).
   - **TLB lock-free 64 entradas para big pages + `ContiguousRunCache<512>` com L1 TL MTF 16 entradas** (`memory_manager.{h,cpp}`, `contiguous_run_cache.h`): `DeviceContiguousSize walks = 0,00`, `GpuToCpuAddress -56%`.
   - **Fingerprint XOR 4 ciclos + `last_transition_hint` (sem swap de chave 250 B)** em `GraphicsPipeline::Next`: sumiu do WPR (`0,00%`).
   - **`BufferWriteStates` O(6) por núcleo + `FoldPendingAndRange`**: `DrainClaimsInRange` sumiu (`0,49% → 0,00%`).
   - **Guarda `if (ledger_marks)` em todos os `pending.Raise(...)`**: `PendingPositions::Raise` sumiu (`0,72% → 0,00%`).
   - **Políticas padrão promovidas em `policy_registry.h`**: `posted_buffer_ops=on`, `posted_fence=on`.
   - **Cache TL 256 entradas em `ShaderCache::TryGet`**, `CompactUniformPoolPagesBase<2048>`, `Maxwell3D::DirtyState` empacotado, `MWAITX` em `BackLoopImpl`, `BindingMemo` 4-way em `native_storage_memo`/`storage_resolve_memo`.
4. **Wave 5A (no working tree, validada visualmente pelo usuário):**
   - `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` + `EXP75` spin preciso com teto 20% CPU (`EDEN_HIRES_CLOCK`, `EDEN_PRECISE_TIMER_SPIN_US=600`, `EDEN_HOSTTIMING_SPIN_BUDGET=20`, `EDEN_HOSTTIMING_CRITICAL=1`).
   - `DeferFragmentBarrier` + `SamplesRenderTarget` com `FeedbackBank` e `has_shader_stores` (`EDEN_DEFER_FRAGMENT_BARRIER=1`).
   - `EXP112` read-back de runs contíguas GPU-modified até 256 KiB (`EDEN_READ_RUN_KB=256`).
   - Diagnóstico `[ForcedWaitCaller]` — **identificou com 100% de certeza** a origem dos `36–42 waits/s` (`56–118 ms/s`) de `Forced fence wait`!

---

## 4. O que NÃO Funcionou (Descartado / Revertido — NÃO Repetir)

| Experimento / Ideia | Resultado medido | Motivo / Destino |
| --- | --- | --- |
| `EDEN_FLUSH_DRAWS=4096` (sozinho) | Ocarina caiu **`40,34 → 33,61 FPS`** (`-6,7 FPS`) | Atrasar submits deixou `Forced fence wait` explodir de `75 → 303 ms/s` (`9,0 ms/wait`) e `Read back host GPU` saltar de `2,7 → 7,7 ms`. |
| `EDEN_FLUSH_DRAWS=4096` + `diag_ceiling=early-no-flush` | Ocarina caiu **`40,34 → 27,30 FPS`** (`-13,0 FPS`) | Suprimir flushes das cópias antecipadas matou o overlap da GPU (`Read back host GPU` `9,24 ms`). |
| `EDEN_POLICY=posted_fence=post,download_lots=positional` | Ocarina caiu **`40,34 → 37,66 FPS`** (`-2,7 FPS`) | `GPUBack` piorou `+4,5 ms/fr` (`18,4 → 22,9 ms`) apesar de cortar `Forced fence wait` (`118 → 12 ms/s`) e `Read back` (`319 → 46 ms/s`). Vale estudar *por quê* `positional` cortou esses waits sem o custo extra na `GPUBack`, mas a combinação atual regride. |
| `EDEN_POLICY=gpu_thread_placement=off` | Ocarina caiu **`40,34 → 39,28 FPS`** (`-1,1 FPS`) | `GPUBack` piorou `+2,6 ms/fr` e `game` `+1,8 ms/fr` por colisão SMT. Manter `pin` ativo! |
| `EDEN_POLICY=list_cut_render_wait=mark,list_cut_target=writer` + `EDEN_SKIP_CACHE_SIZE_KB=16` | Ocarina `40,00 FPS` (neutro) | `front waiting` caiu apenas `27,2% → 24,9%`, `back` `18,4 → 18,2 ms`. |
| `EDEN_JIT_UNSAFE_EXTRA=3` (`ReducedErrorFP + InaccurateNaN`) | Ocarina `38,97 FPS` (neutro/ruído) | Não moveu o teto de ~40 FPS porque `CPUCore_0` está girando em polling/espera ligada à GPU. |
| `render_marks=ledger` + `posted_dispatch=on` (Wave 4D) | `GPUBack` piorou **`+1,7 ms/fr`** | Revertido para `render_marks=sticky`, `posted_dispatch=off`. |
| `EDEN_ARB_SPIN=8` (Wave 4D) | Piorou Ocarina | Revertido para `0`. |
| Quebrar `scoped_lock{buffer_cache.mutex, texture_cache.mutex}` em `fence_manager.h:595` (Wave 4E) | Regrediu Ocarina | Revertido na Wave 4F. |
| `uniform_bind_memo` 8-way (Wave 4E) | `BindGraphicsUniformBuffer` subiu a `1,44%` | Revertido para 1-way (`0,52%`) na Wave 4F. |
| Micro-loop de 16 `_mm_pause()` antes de `MWAITX` em `gpu_split.cpp` (Wave 4E) | Regrediu Ocarina | Removido na Wave 4F. |
| Bloom filter 64-bit no `HandleSnap` + `std::vector<u8>` (Wave 4F v1) | Saturou e custou `+7,5%` core (`InvalidateHandleSnapRangeLocked 3,97%`, `memset 2,12%`, `RtlBackoff 0,93%`) | Substituído por bitmap atômico exato 1-bit/página + `SharedBlockBytes` (`make_unique_for_overwrite`) na Wave 4F-v2 (todos caíram para `0,00%`). |
| `CityHash64` + swap de chave 250 B em `GraphicsPipeline::Next` (Wave 4F v1) | `+0,65%` core | Substituído por fingerprint XOR 4 ciclos + `last_transition_hint` (sem swap) na Wave 4F-v2 (`0,00%`). |
| Contadores atômicos `LOCK XADD` a 600k/s em `WriteBlockCachedMemo` (Wave 4F v1) | `+0,46%` core | Trocados por `thread_local u64` na Wave 4F-v2. |
| `Puller::FenceOperation::Acquire` skip-if-ready (Wave 5A) | 0 hits no Ocarina (neutro, seguro manter) | `[ForcedWaitCaller]` provou que os `36–42/s` de `Forced fence wait` NÃO vêm do Puller. |

*(Consultar também a seção 4 de `docs/status.md` para becos sem saída anteriores à nossa rodada.)*

---

## 5. Diagnóstico Exato dos 3 Gargalos Restantes & Plano Priorizado para a Próxima Sessão

### A. Por que o Ocarina parado trava em ~40 FPS (24,8–25,1 ms) mesmo com `GPUBack = 18,3 ms/fr`?

Os logs reais da Wave 5A (`20261206-150239_Main_medio_d45aa98.txt`) provaram a anatomia exata:
- `GPUBack` trabalho puro: **`18,3 ms/fr`** (já dá ~54 FPS sozinho!)
- `GPU Front` trabalho puro: **`11,8 ms/fr`** (`47%`) + **`7,5 ms/fr` esperando drenos (`29,8%`)**
- `GPURender` trabalho puro: **`9,1 ms/fr`** (`36,1%`)
- `VulkanWorker`: **`11,3 ms/fr`** (`45,1%`)
- **RTX 5060 Ti:** `86–90%` util mas apenas **`64 W` (~35% TDP)** e **`5–6%` banda VRAM** (trabalho real ~9–12 ms/fr, picotado por `4.228/s` `WaitForIdle` `ALL_COMMANDS`).
- **Os 3 bloqueadores reais sobrepostos que seguram o quadro em ~25 ms:**
  1. **`QueryCache::RequestGuestHostSync` (`query_cache_base.h:86` → `query_cache.h:936` → `ReleaseFences(true)`) — CONFIRMADO 100% pelo `[ForcedWaitCaller]` (`forced=8256` numa partida!):**
     - Dispara **`36–42×/s` (~1×/quadro)** dentro de `FlushRegion` / `FlushRegionForRead` (`vk_rasterizer.cpp:6235, 6611`) e **congela a `GPUBack` por `1,3–3,3 ms` cada vez (`56–118 ms/s` = `1,5–3,0 ms/fr`!)** esperando TODOS os fences na fila da GPU (`fences ahead = 1,3–3,2 ms`)!
     - **Ação Prioridade #1:** Investigar qual query (tipo/endereço/chamador: `FlushRegion` vs `FlushRegionForRead`) está suja em `QueryCacheBase::FlushRegion` e por que chama `WaitPendingFences(true)` na `GPUBack` (que espera até fences *posteriores* à query!). Possibilidades:
       - Esperar somente o fence/tick daquela query (não drenar a fila inteira com marker no tail!), ou
       - Em `FlushRegionForRead`, devolver o tick da query para a thread leitora esperar em `FinishRead` (como `BufferCache::DownloadMemoryForRead` já faz assincronamente!), liberando a `GPUBack` imediatamente!
  2. **`CPUCore_0` (`game = 91,4–93,2%`, `22,8–23,0 ms/fr`, 90,8% em Dynarmic JIT `[no-module]`):**
     - Provamos cruzando runs de `33,6 FPS` vs `40,3 FPS` que quando a GPU atrasa `+5 ms/fr`, `CPUCore_0` queima `+2,3 ms/fr` extras (polling ativo no guest esperando GPU/present/evento), mas mesmo sem esse extra ele ainda consome ~20 ms/fr!
     - **Ação Prioridade #2:**
       - Conferir por que `CPUCore_0` queima 20–23 ms/fr em JIT (comparar `fritchii-v65` `src/dynarmic/backend/x64/emit_x64_vector.cpp` [+4 KB] e `load_store_atomic.cpp`, e conferir se o jogo espera present em `graphics_supervisor.cpp` — `ReportedAvailability` `depth = 2` vs `frames_ahead` / `m_release_poll` 1 ms!).
       - Olhar `graphics_supervisor.cpp:988`: `m_release_poll` roda em polling de **1 ms** (`ScheduleLoopingEvent(1 ms, 1 ms)`) em vez de sinalizar imediatamente no callback de conclusão do syncpoint/compositor! Isso adiciona latência artificial à devolução do buffer de present!
       - Verificar `gpu_thread_placement=pin`: hoje reserva 3 núcleos físicos exclusivos (`front`, `back`, `render` — `render` 64% ocioso!) deixando só **5 núcleos físicos** para **6 núcleos ARM64 do Switch 2 + `VulkanWorker` (45%) + `HostTiming` + OS**. Testar um plano de afinidade que mantenha `GPUBack` exclusivo e junte `GPURender` (`36%`) + `VulkanWorker` (`45%`) no mesmo núcleo físico (compartilhando L1/L2 dos chunks!) liberando um **6º núcleo físico** para os 6 núcleos do Switch 2!
  3. **`E waited for R` (`63–72 ms/s`) + `WaitForIdle` (`4.228/s` = 105/quadro) + `Split front` (`207 ms/s` `list cut` + `208 ms/s` `semaphore acquire`):**
     - `memory flush` chama `CatchUpRender` **`2.853/s` (`26,7–34,4 ms/s`)**: instrumentar qual dos 6 call sites (`vk_rasterizer.cpp:6213, 6253, 6288, 6470, 6475, 6502, 6586, 6972`) dispara `2.853/s` e eliminar catch-ups sem escrita pendente em R.
     - Otimizar `WaitForIdle` (`4.228/s`): elidir barreiras `ALL_COMMANDS` redundantes consecutivas ou quando não houve escrita shader/compute/transfer desde o último WFI.
     - `GPUBack` CPU restante (`18,3 ms/fr` → alvo `< 14 ms/fr`): `BackLoopImpl` (`7,66%`, `back idle 55–60k/s` — `EXP39` batch publish), `TryPostDraw` (`3,72%`), `CaptureHandles` (`1,79%` + `lambda_6 0,95%` + `GetSubmappedRangeImpl 0,94%`), `EXP118` (delta draw path), `EXP119` (report runs para `92.475/s` occlusion reports), `EXP124` (compute macro inline upload batching), `EXP52`/`EXP55` (patch incremental da pipeline key), `BufferCache` (`10,4%`).

### B. Problema de VRAM e Engasgos ao Andar / Girar Câmera no Zelda (relatado pelo usuário)

Confirmado no log `20261206-150239_Main_medio_d45aa98.txt` (trecho andando `200..275s`):
- VRAM saltou de **`5.238 → 7.548 MiB`**; criação/deleção disparou para **`508–541 imagens/s` (`collector` deletando `224–339/s`!)** e gerou **`8 quadros > 100 ms` sem nenhuma compilação de shader**!
- **Ação Prioridade #1 para fluidez/VRAM (todas no `fritchii-v65`, 100% gerais sem `if` por jogo):**
  1. **`EXP121` (download assíncrono nas evicções do `TextureCache` collector):** hoje o collector faz download síncrono esperando a GPU a cada imagem GPU-modified evictada (causa engasgos de 2–3 ms e picos > 100 ms!).
  2. **`EXP43` (realocação in-place de render targets que mudam de endereço por quadro) + `EXP64` (aposentar imagens antigas do mesmo formato sem uso há 16 quadros no clear) + `EXP68` (depth clear com scissor ir direto para a imagem exata) + `EXP56`/`EXP77`/`EXP78` (evitar uploads inúteis de targets limpos/recriados).**
  3. **`EXP42`/`EXP66`/`EXP82`/`EXP99`:** ampliar pool de `VkImage` (até 1 GiB / 1800 quadros) e destruir entradas evictadas no tempo ocioso da `GPUBack` em vez do fim do quadro.

### C. Suavidade do FE com Mod 60 FPS (problema conhecido)

- No log `20261206-145750_Main_medio_d45aa98.txt`, FE está em `41,3 FPS` parado (`42–56 FPS` andando), mas teve `1% low 24,0 FPS` com picos isolados (`1 frame > 100 ms`, `lock wait span on R 13,1%` vs `0,1%` no Ocarina!).
- **Pista direta no log do FE:** `lock wait span on R: 13,1%`! Vale perfilar no WPR do FE qual trava está bloqueando `GPURender` (`texture_cache.mutex` vs `buffer_cache.mutex`) e checar o ritmo de `swap_interval` / `vi2` (`graphics_supervisor.cpp:988` `m_release_poll` de 1 ms!).

---

## 6. Ferramentas, Scripts Prontos e Armadilhas Críticas

### Caminhos e repositórios de referência (já clonados em scratch)
- **Repo Vibeden:** `E:\GitRepos\Vibeden` · **Deploy:** `E:\EmuRoms\Emuladores\Vibeden\vibeden.exe`
- **Referência Ocarina (Fritchii v6.5, `61fa4fdda8`):** `C:\Users\leand\.gemini\antigravity\brain\6c7756fd-2888-448c-b804-c3926cbd2f22\scratch\refs\fritchii-v65` — ler `src\common\fritchii_switch_defaults.cpp` (lista todos os `EXP*` validados com ganhos medidos) e `docs\fritchii\switches.md`.
- **Referência FE (`FEFW-Stable-with-60-FPS-Patch`, `de6c900998`):** `C:\Users\leand\.gemini\antigravity\brain\6c7756fd-2888-448c-b804-c3926cbd2f22\scratch\refs\fefw-17616`.
- **Script de benchmark + pan + WPR:** `C:\Users\leand\.gemini\antigravity\brain\6c7756fd-2888-448c-b804-c3926cbd2f22\scratch\bench_run.py`
  - Uso (sempre com `BypassSandbox: true`):
    `python bench_run.py {oot,fe} <tag> [--window 32] [--wpr <out.etl>] [--no-pan] [--profile "medio KEY=VAL ..."]`
  - Scripts canônicos do repo também em `E:\EmuRoms\Emuladores\Vibeden\tester\` (`arm.py`, `fe_arm.py`) e rotas em `E:\GitRepos\Vibeden\tools\debug-server\routes\`.
- **Build + deploy (sempre `BypassSandbox: true`):**
  `& "E:\GitRepos\Vibeden\tools\windows\vibeden.ps1" build; if ($LASTEXITCODE -eq 0) { & "E:\GitRepos\Vibeden\tools\windows\vibeden.ps1" deploy }`
- **WPR / ETL:** `schtasks /run /tn WPR-Start` / `WPR-Stop` / `WPR-Cancel` → `E:\EmuRoms\Emuladores\Vibeden\logs\profile.etl`. Análise com `tools/etl-ledger/etl_ledger.py --process vibeden`, `scratch\diagsession_top80.py`, `scratch\diff_wpr.py`, e `tools/perf-report/perf_report.py <log> --summary --from <A> --to <B>`.

### Armadilhas críticas (NÃO repetir!)
1. **`vibeden.ps1 run` limpa todas as variáveis `EDEN_*` externas do ambiente!** Nunca passar `EDEN_*` via `--env` do `bench_run.py` — sempre passar dentro de `--profile "medio EDEN_FOO=1 EDEN_POLICY=..."` e conferir no log (`[Policy]` / linhas de inicialização) se teve efeito real.
2. **Desktop isolado `exebox-...`:** o shell do agente nasce na Sessão 1, `WinSta0`, mas num desktop isolado (`Desktop: 'exebox-...'`, `ForegroundWindow=0`), então o usuário ouve o áudio mas não vê a janela (e nunca tentar furar esse limite). As métricas de FPS batem em ~0,5 FPS com o desktop visível do usuário; se o usuário quiser testar na tela dele, avisar e não abrir `vibeden.exe` em paralelo.
3. **Não rodar comandos pesados durante a janela de medição limpa** do `bench_run.py` (esperar o término reativamente).
4. **PowerShell 5.1 (não bash, não pwsh 7):** não usar `&&`/`||`; para scripts Python inline com aspas, usar here-string `@' ... '@ | python -`. Usar `python`, não `python3`.
5. **Sandboxing do git:** `git add`/`git commit` falham no sandbox com `.git/index.lock: Permission denied` → rodar com `BypassSandbox: true`.
6. **MSVC / Qt:**
   - Nunca usar `slots`, `signals` ou `emit` como identificadores em headers alcançáveis de `src/yuzu` (macros do Qt quebram o build).
   - Nunca usar `static constexpr` dentro de struct local de função (MSVC `C2246`).
   - Nunca colocar `#ifdef` dentro de argumentos da macro `LOG_INFO(...)` (MSVC `C5101`/`C2760`).
   - Preservar CRLF onde já existe (`texture_cache.h`).
7. **Sem `if` por jogo** (`AGENTS.md` §4) — nunca portar `OcarinaOfTimeProgramId` ou cheques de título/build-id do Fritchii.
8. **Não esquecer antes de fechar/promover ao `main`:**
   - Remover o log diagnóstico `[ForcedWaitCaller]` de `query_cache.h`/`puller.cpp` depois de resolver `QueryCache::RequestGuestHostSync`, e apagar `docs/tasks/perf-round-handoff.md` com `git rm` ao encerrar a rodada.
   - Atualizar e rodar testes Catch2 (`src/tests/video_core/guest_write_notice.cpp:1453-1454` espera `UniformPoolState::Slots`, atualizado para `2048` na Wave 4A; mais `memory_tracker`, `page_ledger`, `download_lots`, `read_downloads`, `render_view`, `range_sets`, `contiguous_run_cache`, `binding_memo`, `geometry_binding_memo`, `usage_tracker`).
   - Atualizar `docs/code-index.md` para os novos arquivos (`src/common/spin_recursive_mutex.h`, `src/dynarmic/src/dynarmic/backend/x64/shared_code.h`, `src/dynarmic/src/dynarmic/common/fritchii_cheap_barriers.h`, `src/video_core/renderer_vulkan/vk_side_queue.{h,cpp}`) e rodar `python -I tools/code-index/code_index.py --check` e `python -I tools/docs-check/docs_check.py --check` + `--commits origin/dev..HEAD`.
   - Verificação visual obrigatória de `scene.png`, `scene_pan1.png` e `scene_pan2.png` nos dois jogos ao final de cada lote.
