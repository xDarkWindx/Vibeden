# Pedido em aberto ao revisor

Revisão do diff de **`QC-1` (parte 1 do Bloco Crítico 4)** — commit `ddd21ab`, relato em `docs/draw-path-plan.md` **`32.103`** (commit `82a3008`, sobre `5100ba3`):

- Conferir fidelidade ao desenho fechado (`32.96` item 1 + `32.99` + `32.100`):
  - `ReportOperation` nomeada (`<= 48 B`, `is_trivially_copyable`, `is_nothrow_move_constructible`, guardando `QueryLocation::raw`) construída **após** o retorno rápido de `Payload` em `query_cache.h`.
  - `FenceManager::OperationList` em `std::vector` reciclado (`spare_operations`, `kMaxSpareLists = 16`, `kMaxRetainedCapacity = 4096`), `clear()` fora do `guard` e devolução dentro do lock já existente em `ReleaseThreadFunc` (`0` travas novas).
  - **`BC4-D3`:** teste TSan em `fence_manager_deferred.cpp` cobrindo produtor simulando `R` + `E` + thread de fences.
  - **`BC4-D4`:** atualização do item 3 de `ring_shortcuts` em `docs/env-switches.md` no mesmo commit.
