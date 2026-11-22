# Pedido em aberto ao codador

Implementar e verificar **`QC-1` (parte 1 restante do Bloco Crítico 4)** — **1 commit compilável**, sobre o HEAD do `dev` (`TC-M1` já integrado em `ee013c2`), pelo desenho fechado e aprovado em `docs/draw-path-plan.md` **`32.96`** (item 1) + parecer **`32.99`** + fechamento **`32.100`** (incluindo **`BC4-D3`** e **`BC4-D4`**):

1. **`ReportOperation` nomeada de 48 B (`src/video_core/query_cache/query_cache.h`):**
   - Substituir a lambda de 56 B em `QueryCacheBase::CounterReportAt` por functor nomeado `ReportOperation` com `static_assert(sizeof(ReportOperation) <= 48 && std::is_trivially_copyable_v<ReportOperation> && std::is_nothrow_move_constructible_v<ReportOperation>)`, dropando apenas o ponteiro `streamer` (lido de `impl->streamers[stream_id]`, imutável após o construtor em `query_cache.h:132`, mantendo `pointer`/`pointer_timestamp`/`query_base` na thread produtora).
   - Mover a construção de `ReportOperation` para **depois** do retorno rápido de `Payload` (`query_cache.h:334–384`).
   - **`BC4-D4`:** atualizar o item 3 de `ring_shortcuts` em `docs/env-switches.md` no mesmo commit (a captura unificada de 48 B substitui a ramificação antiga de `ring_shortcuts`).

2. **`FenceManager::OperationList` em `std::vector` reciclado (`src/video_core/fence_manager.h`):**
   - Trocar `std::deque<std::function<void()>>` por `std::vector<std::function<void()>>` com pool reciclado `spare_operations` (`kMaxSpareLists = 16`, `kMaxRetainedCapacity = 4096`): `clear()` fora de `guard` e devolução dentro do lock já existente em `ReleaseThreadFunc` (`0` travas novas).

3. **Testes + mutantes (`frame-stats-harness` / `fence_manager_deferred.cpp`):**
   - `static_assert` de tamanho/trivialidade/nothrow-move de `ReportOperation`; contagem de alocações = `0` em chamadas repetidas de `SignalFence` + `ReleaseThreadFunc` após warmup; retorno rápido de `Payload` sem construir operação; cap de `kMaxSpareLists` e `kMaxRetainedCapacity`.
   - **`BC4-D3`:** teste sob **TSan** incluindo produtor simulando **`R`** (serializado com `E` via `CatchUpRender`/pacotes) além de `E` e da thread de fences, cobrindo a serialização de `uncommitted_operations`.
   - Mutantes (quebrar reciclagem ou estourar SBO `> 48 B`) derrubados por asserção.

**Verificação obrigatória (`AGENTS.md` 6):** `frame-stats-harness` (`O2` + `TSan` + `ASan/UBSan`), `query-segments-harness`, mutantes que cobrem o código tocado + novos mutantes de `QC-1`, `sh tools/msvc-check/run.sh ee013c2` (0 achados), `docs_check --check` + `--commits` e `code_index --check`. Relato curto em `docs/draw-path-plan.md` (**`32.103`**) e 1 linha em `docs/history/validation-log.md`.
