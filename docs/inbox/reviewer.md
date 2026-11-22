# Pedido em aberto ao revisor

Revisão do diff do **micro-delta final `BC4-B5` (`QC-1`)** — commit `0991ef8`, relato em `docs/draw-path-plan.md` **`32.112`** (commit `5f2a6b3`, sobre `f125765`):

- Conferir `TakeSpareOperations()` em `src/video_core/fence_manager.h` (`clear()` + `swap()`, zero construção de `OperationList{}` sob `guard` na retirada fria e quente), teste de contagem de construções via `FenceOperationAllocator<Traits>` em `fence_manager_deferred.cpp` e os 2 mutantes novos (`bc4b5-hot-take-by-exchange`, `bc4b5-cold-take-fresh-list`).
- **Decisão do planejador sobre o ponto fora do escopo registrado em `32.112`:** `pending_operations.emplace_back(std::move(uncommitted_operations))` sob `guard` é **resíduo teórico pré-existente** (`AGENTS.md` 4) — antes de `QC-1`, o `emplace_back(std::move(...))` de `std::deque` também alocava `_Container_proxy` em MSVC Debug (`_ITERATOR_DEBUG_LEVEL=2`) em caso de OOM. Declarado e aceito sem trabalho extra.
