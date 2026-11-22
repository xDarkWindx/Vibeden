# Pedido em aberto ao revisor

1. **Revisão do diff do Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`)** — commits `4850e0a7`, `3392ab8c`, `36c4a504` (relato em `docs/draw-path-plan.md` **`32.97`**, commit `378379e3`):
   - Conferir fidelidade ao desenho fechado (`32.89` + `32.92` + `32.94`, aprovado em `32.95`), especialmente os pontos listados em `32.95`: os 4 sítios de `MemoryRead`, todo uso de `params` em `FrontRunMacro`/`FrontRunOnBack`, bypass `8/64` antes das consultas ao rastreador, subidas de geração com um teste cada, e teste TSan usando `MemoryTrackerBase` e `UniformKeepTable` reais (`BC3-D17`).

2. **Revisão do diff de `TC-M1` (parte 2 do Bloco Crítico 4)** — commit `ee013c2` (cherry-pick limpo de `coder-tc-m1` `47a752f3`; desenho fechado em `docs/draw-path-plan.md` **`32.96`** item 2 + **`32.99`** + **`32.100`**):
   - Conferir `HandleTableCache<4>` com `memcmp` direto na via MRU antes do `CityHash64` (`BC4-D2`), cap `64 KiB`, regra exata de `cacheable` (sem overflow `u64`), atualização in-place preservando `descriptor_cache` + `cache.rescaled_elements.size() == desc.count` em `pipeline_helper.h`, `InvalidExclusion` sem corromper slot LRU, `PrepareTableLayout`/`DecodeTableElementsFromBytes` e `SlotMemo` 8 B em L1d com wrap `u16`.
