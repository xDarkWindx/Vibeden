# Handoff da Rodada de Otimização — Vibeden (Ocarina & Fire Emblem)

Arquivo de passagem entre sessões (`AGENTS.md` §10; apagar com `git rm` ao encerrar a rodada).
Atualizado: 2026-12-07 · Alvo: Windows MSVC x64, Ryzen 7 5700X (8C/16T Zen 3, 512 KiB L2/core), RTX 5060 Ti 16 GB.
Referências concorrentes (neste PC): **Fritchii v6.5 (Clang 22.1.8)** Ocarina **`53 FPS` (`19,2 ms`, low 47, VRAM 4,1 GB, Front/Back 17,0 ms, Game 12,5 ms)** · **FEFW v1.7.6.16** FE **`44 FPS` (`22,7 ms`)**.
Metas da rodada: **Ocarina ≥ 60 FPS (`~16,7 ms`)** ou **FE ≥ 50 FPS (`~20,0 ms`)**, mantendo **100% fidelidade visual** (`scene`, `scene_pan1`, `scene_pan2`) e **zero `if` por jogo** (`AGENTS.md` §4).

---

## 1. Estado Atual Estável (Pronto na `dev` e Implantado)

- **Atualização (rodada seguinte, `dev` em `3e281d55`, implantado):** `27d55981` política `feedback_barrier=written` (padrão novo): draw que amostra a profundidade ligada só fecha o render pass se o pass escreveu profundidade/estêncil desde o início. Ocarina `40,4 → ~51,4 FPS` (mesmo build, 2ª execução), `>40 ms` `0–3/min`; FE sem mudança. A/B em Bananza e Pokopia devido antes do `main`. Diagnósticos novos: `EDEN_GPU_TIME=1` e `EDEN_RP_BREAKS=1` (`docs/tools.md`).
- **Gargalo atual:** `GPUBack` (Ocarina ~17,6–18,6 ms/quadro, ~96% ocupado, perfil plano: `TryPostDraw` ~39%, `BindHostGraphicsUniformBuffer` 8–10%, compute ~13%). FE: GPU 70,7% ocupada, `GPUBack` 78%, 9.224 dispatches/s e 8.215 render passes/s; o FE não está limitado pela GPU.

- **HEAD estável:** `643f13e7` (código do emulador em `d36def89`, Wave 21A; `+2` commits só de testes/índice: `11be9f84`, `643f13e7`).
- **Binário implantado:** `E:\EmuRoms\Emuladores\Vibeden\vibeden.exe` (`d36def8932`, 100% limpo).
- **Verificações verdes no HEAD:**
  - `vibeden.ps1 tests` (`[policy-pure]`): **207/207 test cases, 7.647/7.647 assertions PASS**.
  - `tests.exe "[query-segments]"`: **37/37 test cases, 1.597.374/1.597.374 assertions PASS**.
  - `code_index.py --check`: **0 problemas** (`635` arquivos, `685` caminhos).
  - `docs_check.py --commits origin/dev..HEAD`: **0 problemas** em todos os commits.
  - `texture_cache.h`: CRLF preservado (`5.144` CRLF, `0` LF-only).
  - Visual conferido (`scene.png`, `scene_pan1.png`, `scene_pan2.png`): **100% limpo nos dois jogos** (`wave21a-oot`, `wave21a-fe-clean`).
- **Principais entregas das Waves 6–21A (`8b1828b6..643f13e7`):**
  - **OcclFlag completo (`127fde51`, `45f09c2a`, `13f66af8`, `9d6c7d9d`, `17cb525a`):** injeção SPIR-V BDA + pré-passe 2-pass compatível com `EDS2` (`VK_EXT_color_write_enable` em `GraphicsPipeline::SupportsPrepassDynamicState` / `PlayDraw` / `DrawInternal`) + fallback seguro para `discard_direct` sob `VkQueryPool` aberto (`IsOcclHwQueryActive`, `DeferNextVerifyBeginQuery`). Validado em `EDEN_OCCL_FLAG=2`: **`2.971.075` agrees, `q0_f1=0`, `q1_f0=0`, `refused(color_on=0)`**. Em modo 1: **95,25%** slots por flag no Ocarina e **99,93%** no FE; `copies with the wait` caiu `1.852 → 207/s` (`-88,8%`) no Ocarina e `1.193 → 86/s` (`-92,8%`) no FE.
  - **Wave 21A (`d36def89`):** `Samples::MaxSlices` `256 → 960` (`sample_segments.h`, `queries_segment_sum.comp` `zero_mask[30]`, selos por limite `-80%`); estreitou barreiras de `QueriesSegmentSumPass::Run` e `ListSlotBuffer` (tirou `ALL_COMMANDS`); `BufferCacheRuntime::CopyBufferToDownload` (barreira `HOST_READ` em vez de flush global `GRAPHICS_COMPUTE`).
  - **Estruturais anteriores (`1a29e46d..d05d8881`):** `ISyncpointSupervisor`/`IVi2Session` orientados a evento; `ContiguousRunCache<2048>` (`DeviceContiguousSize walks` `-99,95%`); `IsRangeCpuCleanFast` O(1); `NativeStorageGlobalMemo` com tags L1D; `QueryPageTable` bitmask O(1); macro HLE Turing por hash de bytecode; `FrontQmdView` com rastreamento ranged; `Puller` suspende `AcquireEqual` latched sem drenar `GPUBack`; `HandleRasterizerWrite` limpo + `StoreMemo<8>`; `RasterizerMarkRegionCached` com sub-faixa justa de `VirtualProtect`; `SpeculativeHandles` com comparação strided + recuperação com backoff.

---

## 2. Evolução Medida (GPU ociosa, `medio`)

| Marco | Ocarina (sacada) | OoT `busy/draw` | OoT `>40 / >50 ms` · `1% low` | FE (praça) | FE `busy/draw` | FE `>40 ms` · `1% low` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Âncora `docs/status.md` | `35,2 FPS` (`28,4 ms`) | `9,90 µs` | `0/min` · `27,0 FPS` | `32,2 FPS` (`31,0 ms`) | `6,50 µs` | `0/min` · `23,3 FPS` |
| Wave 5H (`1883812e`) | `39,0–39,9 FPS` | `8,94–9,14 µs` | `0/min` · `30,2–31,6 FPS` | `41,55 FPS` | `5,67 µs` | `0/min` · `33,8 FPS` |
| Wave 20B (`17cb525a`) | `39,99 FPS` (`25,0 ms`) | `7,41 µs` | `>50 ms: 3/min` | `43,27 FPS` (`23,1 ms`) | **`4,91 µs`** | `0/min` |
| **Wave 21A (`d36def89`)** | **`40,86 FPS`** (`early-no-flush`, 15s: `41,13`) | **`7,34 µs`** | **`>50 ms: 0/min`** · `22,1 FPS` | `40,9–43,3 FPS` *(variação NPCs ~1–2 FPS)* | `4,91–5,25 µs` | `3/min` · `27,0 FPS` |

*Nota de ruído (`AGENTS.md` §5.5):* a praça do FE varia `~1–2 FPS` (`3.730–3.758` draws/fr) conforme a posição dos NPCs entre execuções; `diag_ceiling=early-no-flush` no Ocarina (`20261207-064329`) derrubou `submits/s` `3.087 → 797/s` (`-74%`), `worker` `50,1% → 43,0%`, `>50 ms` `3 → 0/min` e `early copies dropped` `191 → 0`.

---

## 3. O Que Foi Tentado Sem Resultado ou Regrediu (NÃO Repetir)

| Tentativa | Efeito medido | Motivo / Lição |
| --- | --- | --- |
| **Wave 21B (`1740a0da`, revertida):** `UpdateMemo<4096>` + `UniformPoolState<4096, 16 MiB>` + `UniformBindGlobalMemo<4096>` + `FlushProcessWriteBuffers` em `LandingWriteGate` | FE `back 4,91 → 5,22 µs/draw`, `Read landing 31,0 → 41,5 µs/lote`, `OnCPUWrite wait 4,65 → 8,06 ms/s`, `game 18,7 → 19,3 ms` | **Estouro do L2 de 512 KiB do Zen 3** (`+667 KiB` no `GPUBack`; `UpdateMemo<4096>` deu **0 hits extras** pois vértices são ring dinâmico; `UniformPool<4096>` reduziu só `-2,6%` de bytes copiados) + **`FlushProcessWriteBuffers` dispara IPI global 76–178×/s**. *(Obs.: só o `UniformBindGlobalMemo` subiu hit rate `14,6% → 83,1%` — se retestar, usar tabela compacta `≤ 24 KiB` isolada!)* |
| `UniformPoolState<8192>` e `UpdateMemo<4096>` (rodada anterior, `346935d1`) | Mesmo estouro de L2 | Mantido `UniformPoolState` 2048 slots / 8 MiB e `UpdateMemo` 512 slots (2-way). |
| `EDEN_POLICY=posted_blit=proven,uniform_keep_index=page,diag_ceiling=early-no-flush` juntos no FE (`w21a-fe-pol1`) | FE `back 4,91 → 5,30 µs/draw` (`+1,4 ms/fr`), `R post configure 4,9% → 8,5%` | `posted_blit=proven` paga rastreio de `ConfirmedGpuImages` em 3.734 draws/fr (`+3,6%` em R para salvar `-6,4 ms/s` em E); `uniform_keep_index=page` teve `0/s` perguntas sob `uniform_keep_reuse=pool`. |
| `held_write_answer=registered` (+ `EDEN_VOLATILE_PAGES=2`) | FE despencou **`43,43 → 28,01 FPS`** | Nunca ativar como padrão; manter `held_write_answer=mirror`. |
| `BW3 Quiet` revogando `UniformPool` (`f647ba8c`) | Regressão por churn de revogação | Revertido em `f647ba8c`. |
| `EDEN_FLUSH_DRAWS=4096` | Ocarina caiu `40,89 → 36,87 FPS` | Mata sobreposição CPU/GPU; manter `NATIVE_FLUSH_DRAWS = 128`. |
| `download_lots=positional` / `render_marks=ledger` | FE caiu `43,43 → 40,59 FPS` / `+1,5 ms/fr` em `Back` | Overhead maior que o ganho. |
| `vk_scheduler` worker spin > 0 (`227d0bab`) | Sem ganho / contenção SMT | Revertido para `0 µs`. |
| `EDEN_DISPATCH_BARRIER=off` (teto: sem barreira antes de dispatch) | FE `42,2/41,7` contra `42,0 FPS` na mesma sessão | A GPU não limita o FE; cortar barreiras de GPU não move o quadro. |
| `EDEN_WFI_LAZY` (pular barreira de WFI sem escrita pendente) | Só 14% dos WFIs evitáveis | Sem ganho mensurável. |
| `posted_dispatch=on` (+ `compute_sides=split`) | Ocarina para de apresentar quadros após ~1:26 | Trava; beco em `docs/status.md`. |
| Pausa do laço próprio do JIT, cerca adiantada, `LIST_END_LAZY`, `GPU_CEIL`, `HELD_TRACKED` | Sem ganho ≥ 1 ms | Descartados (experimentos de `getenv`). |
| `RingCapacity = 1024` (Wave 5D) / `InlineSkip` ramo `locked-clean` (Wave 5H) / `EDEN_GPU_PIN_MODE=1` | Regressões de `1,3–2,1 FPS` | Mantido `RingCapacity=256`, apenas `InlineSkip` lock-free, e `gpu_thread_placement=pin`. |

---

## 4. Armadilhas Confirmadas (Ler Antes de Mexer)

1. **Orçamento de cache L2 do Zen 3 (512 KiB/core):** `GPUBack` é extremamente sensível a tabelas grandes. Qualquer novo memo/cache em `BufferCache` deve caber em `≤ 16–32 KiB` (ou usar tag array compacto de `u16`) e provar redução real de `back busy/draw`.
2. **Nenhuma syscall com IPI global no caminho quente:** `FlushProcessWriteBuffers()` e `VirtualProtect()` (`NtProtectVirtualMemory`) causam IPI/TLB shootdown em todos os 16 threads lógicos.
3. **OcclFlag sob `EDS2` e `discard_direct`:** O padrão do Vibeden é `Renderer.dyna_state = EDS2` (`extended_dynamic_state_3_blend == 0`); o pré-passe 2-pass depende de `VK_EXT_color_write_enable` (`color_write_enable_dynamic`). Nunca rodar `discard_direct` (`EarlyFragmentTests`) com `VkQueryPool` aberto (o contador HW conta fragmentos descartados → `q1_f0`).
4. **Build e ambiente Windows:**
   - `clang-cl.exe` **NÃO está instalado** no VS18 desta máquina; compilar sempre com MSVC (`vibeden.ps1 build`). `vibeden.ps1 build -Pgo Generate/Use` existe para PGO MSVC (não comparar PGO contra não-PGO sem declarar).
   - **Arquivos locais pré-existentes em `E:\GitRepos\Vibeden` (NUNCA usar `git stash` nem `git reset --hard` lá):** `src/video_core/renderer_vulkan/vk_present_manager.cpp` + untracked `build-step.sh`, `tools/windows/{README vibeden.md,clang-build.txt,vibeden.recent.txt}`.
   - PowerShell 5.1: sem `&&`/`||` (usar `;` e `$LASTEXITCODE`), `python` (não `python3`), `git grep` em vez de `Select-String -Recurse`.
   - `EDEN_*` e `EDEN_POLICY` devem ir **dentro** de `--profile "medio KEY=VAL ..."` no `bench_run.py` (nunca via env externo, pois `vibeden.ps1 run` limpa o ambiente).
   - Sempre checar `nvidia-smi` (`utilization.gpu < 10%`) antes de medir; se um teste parecer travado, **tirar screenshot antes de assumir hang** (pode estar no menu).
   - Sem `slots`/`signals`/`emit` em headers alcançáveis de `src/yuzu`; sem `static constexpr` em structs locais (MSVC C2246); sem `#ifdef` dentro de args de `LOG_INFO`; preservar CRLF em `texture_cache.h`.
   - `docs_check.py --check` tem 2 problemas pré-existentes fora do nosso escopo (`AGENTS.md` 13 KiB e `tools/logs-index/test_logs_index.py:3`); rodar sempre `code_index.py --check` e `docs_check.py --commits origin/dev..HEAD` (`0` problemas).

---

## 5. Próximos Passos Priorizados (Guiados pelos Perfis Vivos `sample_prof.py`)

Ferramenta pronta: `python "C:\Users\leand\.gemini\antigravity\brain\43a2eb54-9b19-4e07-8231-499ff0937dee\scratch\sample_prof.py" vibeden.exe "CPUCore_0,GPUBack,GPU,GPURender" 6` (usa `vibeden.pdb`).
Perfis salvos: Ocarina (`steps/4326/output.txt`, `GPU 88,5%`, `CPUCore_0 59,6%` spin) · FE (`tasks/task-4462.log`, `GPU 77%`, `GPUBack`/`CPUCore_0`/`GPU`/`GPURender`).

1. **Promover loteamento de `early-no-flush` (A/B isolado no FE primeiro):** no Ocarina já deu **`+1,14 FPS`, `-6,2 ms p95`, `0/min >50 ms`, `-74% submits/s` (`3.087 → 797/s`), `0` held drops** (`20261207-064329`). Testar isolado no FE (`EDEN_POLICY=diag_ceiling=early-no-flush`, sem `posted_blit=proven` nem `uniform_keep_index=page`) e, se neutro/positivo, promover política limpa + atualizar `src/tests/video_core/diag_ceiling.cpp`.
2. **Portar `EXP85` + `EXP88` do Fritchii v6.5 (completamente ausentes no Vibeden; `+4,1 FPS` / `-0,86 µs/draw` no Fritchii):**
   - `EXP85` (`InlineSkipsCaches`, `fritchii-v65/src/video_core/renderer_vulkan/vk_rasterizer.cpp:10544`): pular `buffer_cache.mutex` e `CatchUpRender` em `AccelerateInlineToMemory` para páginas nunca marcadas GPU-written (`12.273/s` inline caught-up no Ocarina; `3.870/s` no FE).
   - `EXP88` (`WriteReachesBuffers`, `fritchii-v65/src/video_core/buffer_cache/buffer_cache_base.h:285`): pular `buffer_cache.mutex` em `InnerInvalidation`/`WriteMemory` quando nenhuma página do intervalo saiu do estado CPU-modified ou foi escrita pela GPU.
3. **Atacar os 3 maiores ganhos do Ocarina vs Fritchii (`40,9 → 53+ FPS`):**
   - **Read back (`710,7 ms/s`!):** `125/s` leituras que dão flush esperando **`5,69 ms` cada** (`host GPU = 4,93 ms`, `85/s` pegando early copy em voo). Investigar `EXP86` (espelhos lock-free de leitura em `fritchii-v65/src/video_core/buffer_cache/buffer_cache_base.h:846`) e por que `host GPU` leva `4,93 ms` (WFI `4.296/s` + `RecordDispatchBarrier` `5.523/s` + `238` imagens criadas/s; barreiras de WFI e dispatch já testadas sem ganho, seção 3).
   - **Split drains (`234 ms/s`, `143/s`, `5,7 ms/fr` no Front):** `semaphore acquire 104/s (190,5 ms/s)`, `equal acquires not met com alvo já publicado = 538/s`. Comparar `fritchii-v65` `EXP12=4/5/6` (`puller.cpp:719`) e `EXP13=4`.
   - **Churn de texturas no Ocarina (`238` criadas/s, `202` deletadas/s, `bad-overlap` `331 MiB/s`, `clear 4,0%`):** descobrir por que `[TextureChurn]` logou `relocated=0 retired=0 clear_exact=0 depth_skip=0` mesmo com `EDEN_TC_RT_CHURN=1`.
4. **Atacar `GPUBack` e `CPUCore_0` no FE (`43,3 → 50 FPS`, faltam `~3 ms`):**
   - **`UniformBindGlobalMemo` compacto (`256 × 2 = 512` entradas, `~24 KiB` isolado) + L1 `uniform_pool_hints` (160 B):** reaproveitar o salto de hit rate `14,6% → 83,1%` da Wave 21B **sem** estourar o L2.
   - **Reduzir `NtProtectVirtualMemory` (`2,2%` em `CPUCore_0` + `1,6%` em `GPUBack`):** identificar quem chama `UpdatePagesCachedCountNoLock` durante `OnCPUWrite` no FE quando `images created = 0`.
   - **Reduzir `GPURender` (`33–36%` spin em `MonitorWaitU64Change`) e testar afinidade de 2 cores GPU (`GPUBack` isolado, `GPU`+`GPURender` compartilhando) vs `pin` de 3 cores** no 8C/16T quando 5–6 cores guest estão ativos.
   - **Front (`GPU`) no FE:** `FrontWrite` (`7,2%`), `FrontRunMacro` (`5,2%`), `std::unordered_map<u64, NativeQmdScheduler>::_Try_emplace` (`1,4%`), `vector::_Insert_counted_range` em `FrontCallMultiMethod` (`1,3%`).
   - **Última milha (após ganhos algorítmicos):** avaliar `vibeden.ps1 build -Pgo` (ou `-DENABLE_LTO=ON`) para fechar diferença MSVC vs Clang 22.

---

## 6. Comandos Rápidos

- **Build + deploy:** `& "E:\GitRepos\Vibeden\tools\windows\vibeden.ps1" build ; if ($LASTEXITCODE -eq 0) { & "E:\GitRepos\Vibeden\tools\windows\vibeden.ps1" deploy }`
- **Testes:** `& "E:\GitRepos\Vibeden\tools\windows\vibeden.ps1" tests ; & "E:\GitRepos\Vibeden\build-tests\bin\tests.exe" "[query-segments]"`
- **Bench:** `python "C:\Users\leand\.gemini\antigravity\brain\6c7756fd-2888-448c-b804-c3926cbd2f22\scratch\bench_run.py" {fe,oot} <tag> --window 25 --profile "medio"`
- **Refs locais:** `C:\Users\leand\.gemini\antigravity\brain\6c7756fd-2888-448c-b804-c3926cbd2f22\scratch\refs\{fritchii-v65,fefw-17616}`
