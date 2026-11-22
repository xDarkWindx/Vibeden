# Pedido em aberto ao revisor

Revisão do diff do **micro-delta final `BC3-B7` + `BC4-B1`** — commits `ab6dd49` e `df7e877`, relato em `docs/draw-path-plan.md` **`32.110`** (commit `f125765`, sobre `ee9614b`):

- **`BC3-B7` (`ab6dd49`):** conferir extração dos dois blocos reais (`PopAsyncFlushes` em `texture_cache.h` e `remap_const` em `maxwell_dma.cpp`), casos `[keep-writers]` em `cache_hooks.cpp`, 9 novos mutantes em `hooks_mutants.py` e restauração de CRLF em `src/video_core/texture_cache/texture_cache.h`.
- **`BC4-B1` (`df7e877`):** conferir teto `<= 64 KiB` em vias pequenas sob crescimento geométrico (`reserve` antes de `assign` em `handle_table_cache.h`), teste com modelo de crescimento do STL VS 2022 17.14 em `native_shader.cpp` e mutantes `b1-small-*` em `handle_table_cache_mutants.py`.
