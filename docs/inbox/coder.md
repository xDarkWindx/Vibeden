# Pedido em aberto ao codador

Fila com **1 lote de estabilidade** (6 sub-itens independentes, classe: localizada, 1 commit compilável por sub-item). **Aguarda aprovação do delta de desenho `14.4` pelo revisor (`docs/inbox/reviewer.md`) antes de começar.** **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Lote A — Estabilidade geral (A1–A6, porte adaptado do Fritchii v6.2 / Lichii)

```text
Papel: codador. Traga a ponta do `dev`.
Item: Lote A de estabilidade (A1..A6). Classe: localizada (6 commits pequenos compiláveis, um por sub-item, citando origem Frizti/Fritchii + SHA no corpo do commit).
Desenho fechado: `docs/architecture-plan.md` 14 (ler 14.1, 14.2 e 14.4 por inteiro — 14.4 fecha A4-B1/+D3, A3-B2, A6-B3 e A2-D1).
Escopo (um commit por sub-item):
- A1: `src/core/core.cpp` (fechar `process` e `general_channel` antes de `kernel.Shutdown()`, manter fila e sinalizar no reuso; origem `0794db25`, Lichii #1932).
- A2: `src/video_core/renderer_vulkan/vk_rasterizer.cpp` (guarda `VK_NULL_HANDLE` em `DispatchIndirect` com `LOG_ERROR` raleado; origem `763871b7`).
- A3: `src/video_core/vulkan_common/oom_fallback.h` (novo, puro), `vulkan_memory_allocator.{h,cpp}`, `vk_staging_buffer_pool.{h,cpp}`, `vk_buffer_cache.cpp` (`ReleaseIdleBuffers`, `CreateBufferOverBudget`, `CreateGuestBuffer` com cooldown 1 s, mantendo `DRAW_SIDE_BACK_ONLY`; origem `cfd69216`/`05a9b32c`, Lichii #1931/#1963).
- A4: `src/video_core/vulkan_common/oom_fallback.h`, `vulkan_device.h`, `vk_texture_cache.{h,cpp}` (`GetMaxSamplerAllocationCount`, `spare_sampler`, `Variant::borrowed`, log raleado; origem `ba590516`).
- A5: `src/video_core/renderer_vulkan/vk_present_manager.cpp`, `vk_swapchain.cpp` (`Device::ReportLoss` em `GetRenderFrame`/`Present`/`DiscardFrame` e recriar fence sinalizada em `DiscardFrame` falho; origem `63f89e23`).
- A6: `src/common/commit_wait.h` (novo, puro), `src/common/memory_detect.{h,cpp}`, `src/common/multi_level_page_table.inc`, `src/common/sparse_large_vector.cpp`, `src/common/host_memory.cpp`, `src/core/core.cpp` (espera curta 50 ms até 5 s no commit limit 1455 e `InstallCommitLimitNewHandler` no `Core::System::Impl`, sem tocar `src/yuzu/`; origem `10ca7744`).
- Testes puros + mutantes cobrindo `commit_wait.h` e `oom_fallback.h`, e atualizar `docs/code-index.md` no mesmo commit dos arquivos novos (`AGENTS.md` 10).
Não tocar: `src/yuzu/`, chaves `FRITCHII_TEST_*` (não adicionar), caminho quente saudável.
Verificação: harness que executar os testes de `commit_wait.h` e `oom_fallback.h` em O2 e ASan+UBSan (0 falhas) + mutações temporárias ou script de mutantes (0 sobreviventes); `sh tools/msvc-check/run.sh <base>` com 0 achados; `docs_check.py --check` e `code_index.py --check`.
Entrega: relato curto (modelo `docs/handoff-template.md`) em `docs/architecture-plan.md` logo após 14.2, linha em `docs/history/validation-log.md`, e esvaziar `docs/inbox/coder.md`.
```
