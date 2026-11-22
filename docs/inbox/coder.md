# Pedido em aberto ao codador

Implementar e verificar o **micro-delta final `BC4-B5` (`QC-1`)** — **1 commit pequeno e compilável**, sobre `f125765`, conforme parecer `docs/draw-path-plan.md` **`32.111`** (`BC4-B3` e `BC4-B4` já fechados):

- **`BC4-B5` (`src/video_core/fence_manager.h:149–152,402–406`):**
  - Na retirada fria e na retirada quente do pool (`PullSpareOperations`), eliminar qualquer construção de `OperationList{}` temporário (incluindo `std::exchange(slot, OperationList{})`) sob `guard` — usar apenas objetos já construídos (por exemplo, `swap` direto entre vetores já existentes), evitando alocação de `_Container_proxy` em **MSVC Debug** (`_ITERATOR_DEBUG_LEVEL=2`) que poderia chamar `std::terminate` em construtor `noexcept` antes do tratamento de `bad_alloc`.
  - **Teste + mutante (`src/tests/video_core/fence_manager_deferred.cpp`, `tools/query-publication-harness/mutants.py`):** cobrir retirada fria e quente verificando zero alocações sob `guard` (inclusive com checagem de iteradores de depuração / proxy ou alocador instrumentado) e mutante recolocando `OperationList{}`/`std::exchange` derrubado por asserção.

**Verificação obrigatória (`AGENTS.md` 6):** `tools/query-publication-harness/fence.sh` (`O2` + `ASan/UBSan` + `TSan`, ordens declarada e aleatória), `query-segments-harness`, mutantes novos e de reciclagem em `tools/query-publication-harness/mutants.py`, `sh tools/msvc-check/run.sh f125765`, `docs_check --check` + `--commits` e `code_index --check`. Relato curto em `docs/draw-path-plan.md` (**`32.112`**) e 1 linha em `docs/history/validation-log.md`.
