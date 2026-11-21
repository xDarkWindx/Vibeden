# Pedido em aberto ao codador

**Delta do Bloco Crítico 1 (`BC1-B4`, `BC1-B5`, `BC1-D11`, `BC1-D12`)** sobre `81d1568` (`docs/draw-path-plan.md` `32.83`) — 2 commits pequenos e compiláveis para fechar o Bloco Crítico 1 antes de despachar o Bloco Crítico 2 (`RT-M1` + `PD2-WFI`, já aprovado em `32.73`/`32.82`):

1. **Commit 1 — `PD2-RT-MEMO` (`BC1-B4`):**
   - Em `src/video_core/render_pages.h` (`MarkedRangeCache`) e `src/video_core/renderer_vulkan/vk_rasterizer.cpp`: substituir a identidade por ponteiro (`const void* memory`) pelo identificador monotônico de instância `std::uint64_t memory_id` vindo de `memory_manager.GetID()` (`src/video_core/memory_manager.h:62`, `memory_manager.cpp:38,45`), tanto em `Entry` quanto em `SlotOf(memory_id, gpu_addr, size)`.
   - **Teste obrigatório (`render_view.cpp`):** reutilização do mesmo endereço lógico/slot com novo `memory_id`, mesma geração `1` e tradução distinta (garantir `Miss`, nunca `Hit`), preservando `Hit` entre draws do mesmo espaço (`memory_id` e geração iguais).

2. **Commit 2 — `PD2-CARRY` + `PD2-SYNC-DIRTY` (`BC1-B5`, `BC1-D11`, `BC1-D12`):**
   - **`BC1-B5` (falha em carry em `R` e `E`):**
     - Expor o estado fatal único em `RenderThread` (`src/video_core/render_thread.h`): `inline std::atomic<bool> fatal_halt{false};` (resetado na criação/destruição de `RasterizerVulkan`), `PublishFatalHalt()` (`release`) e `ThrowIfFatalHalt()` (1 load `acquire`, `[[unlikely]]` lança `std::runtime_error`) — já alinhado ao contrato aprovado de `32.81` (`BC2-B5`).
     - Em `PlayCarried` (`vk_rasterizer.cpp:2080`) / `Channel::Loop` (`render_thread.h:304–321`): ao lançar exceção num carry em `R`, publicar `PublishFatalHalt()` antes de avançar `played`; em `Channel::Loop`, se `fatal_halt` estiver levantado, **não** executar pacotes seguintes já enfileirados (apenas avançar `played` para evitar deadlock no dreno).
     - Em `DrainCarriedOnEngine` (`vk_rasterizer.cpp:2058–2078`): se `RunCarried(op)` lançar em `E`, publicar `PublishFatalHalt()` antes de `~PendingFlag` limpar `has_pending_carried` e relançar (`throw;`).
     - Em `WaitRenderAtFrontDrain` (`vk_rasterizer.cpp:2104–2135`): chamar `ThrowIfFatalHalt()` após `WaitForAllPosted()` e dentro do laço de espera por `has_pending_carried`; em `GpuSplit::WaitListCut` / `WaitListCutSlow` (`gpu_split.h:284–288`, `gpu_split.cpp:404–432`), chamar `ThrowIfFatalHalt()` nos dois retornos rápidos (sem esperar por `R` e sem carry) e mover `WaitForRenderAtDrain()` para fora do destrutor `~RenderToo()`; em `E`, checar `ThrowIfFatalHalt()` nos pontos de entrada (`BeginPostedPacket`/`TryPost*`/`CatchUpRender`/`Lend*`).
     - **Testes obrigatórios (`render_view.cpp`):** (a) falha injetada no 1º de 2 carries em `R` com draw no mesmo pacote, pacote seguinte enfileirado (não executado) e dreno da Frente (observa a falha sem deadlock); (b) falha durante `DrainCarriedOnEngine` em `E` (publica halt, limpa pendência sem travar a Frente e propaga exceção); (c) 3 ramos de `WaitListCut` com e sem halt.
   - **`BC1-D11` (separar espera por espaço de pedido de carry + contadores por motivo):**
     - Em `GpuSplit` (`gpu_split.h`, `gpu_split.cpp:248–307`): separar `front_waiting` (usado por `WaitForSpace`, só precisa de vaga no anel) de `front_waiting_drain` (usado por `WaitForPosition`/`WaitListCutSlow`). Em `StoreConsumed`, chamar `RenderThread::FlushCarriedOnBack()` apenas quando `front_waiting_drain` ou `front_asks_carried` estiver ativo — nunca em `WaitForSpace`.
     - Contar **pacotes** `CarriedOnly` por motivo (`full`, `idle`, `drain`), além das ops em `carried_alone`, para conferir a meta `<500/s` de pacotes no Windows. Testar `StoreConsumed` sob pressão do anel (0 `CarriedOnly`) e no dreno em dia.
   - **`BC1-D12` (custo no caminho quente):**
     - Em `CarryOp` (`vk_rasterizer.cpp:2018`): publicar `has_pending_carried.store(true, release)` apenas na transição `0 → 1` (`was_empty`).
     - Em `Maxwell3D::CallMultiMethod` (`maxwell_3d.cpp:662–711`): evitar incrementar `view_epoch` duas vezes no ramo `default:` que delega para `CallMethod`.

**Verificação obrigatória (`AGENTS.md` 6):** `frame-stats-harness` (`O2` + `TSan` + `ASan/UBSan`), `back-stats-harness`, `query-segments-harness`, mutantes de `render-pages-mutants.py` e `render-view-mutants.py` que cobrem o código tocado (mais novo mutante de `BC1-B4`/`BC1-B5`), `sh tools/msvc-check/run.sh 81d1568` (0 achados), `docs_check --check` + `--commits` e `code_index --check`. Relato curto em `docs/draw-path-plan.md` (`32.84`) e 1 linha em `docs/history/validation-log.md`.
