# Pedido em aberto ao codador

Implementar e verificar o **delta final dos Blocos Críticos 3 e 4 (`BC3-B7` e `BC4-B1`/`BC4-B2`/`BC4-D5`)** — **2 commits separados e compiláveis**, sobre `82a3008`, conforme pareceres `docs/draw-path-plan.md` **`32.104`** e **`32.105`** (`LW-2b` e `FM-1` já aprovados):

1. **Commit 1 — `BC3-B7` (`BC-U2`, `32.104`):**
   - Adicionar **1 caso por escritor exigido** em `32.92` item 3 (`InlineMemory`, `DMAClear`, `DMACopy`, `DownloadBufferMemory`, download de textura em `texture_cache.h`/`fence_manager.h`, e `remap_const` em `maxwell_dma.cpp`; `CachedWriteMemory` já coberto em `cache_hooks.cpp`), passando pelo **caminho integrado ou corpo de produção extraído** (não chamada direta a `RaiseDirtyGenerationRange`), com endereço e extensão conferidos para DMA e texturas.
   - Garantir por mutante (em `uniform-stream-reuse-mutants.py` ou `gpu-written-lists-harness/mutants.py`) que remover a notificação (`NoteGuestWrite` / `NoteDirectGuestWrite` / gancho de texturas) em cada escritor derruba o teste por asserção.

2. **Commit 2 — `BC4-B1` + `BC4-B2` + `BC4-D5` (`TC-M1`, `32.105`):**
   - **`BC4-B1` (`handle_table_cache.h`):** garantir invariante de **no máximo 1 via por grupo retendo storage acima de `kMaxMultiWayBytes` (64 KiB)**, inclusive em alternância com tabelas pequenas (ex.: ao promover/evictar ou ao preencher grande, liberar/encolher `bytes` e `compact` de qualquer outra via grande ou manter storage grande restrito a uma única via fixa). Cobrir sequência mista (pequena/grande alternadas) e retenção de capacidade nos testes + mutante.
   - **`BC4-B2` (`handle_table_cache.h`, `vk_graphics_pipeline.cpp`):** não publicar `valid = true` antes de `CompactTextureTable::Build` completar com sucesso — um erro em `Fill` ou `Build` (ex.: `std::bad_alloc` na reserva) deve deixar o slot anterior coerente ou invalidado (`valid = false`) até uma construção completa, preservando `descriptor_cache` (`current = false`) no caminho de sucesso. Cobrir exceção em `Build`, nova busca da mesma chave (tem de dar miss, não hit vazio) e preservação do caminho de patch no sucesso + mutante.
   - **`BC4-D5` (`buffer_texture_record.h`):** especializar o laço de `DecodeTableElementsFromBytes` para `active_count == 0` (sem laço interno de exclusões por elemento).

**Verificação obrigatória (`AGENTS.md` 6):** harnesses afetados (`frame-stats-harness` / `gpu-written-lists-harness` em `O2` + `TSan` + `ASan/UBSan` para Commit 1; `tools/native-shader-harness/ir_suite.sh` para Commit 2), mutantes novos e tocados derrubados por asserção, `sh tools/msvc-check/run.sh 82a3008` (0 achados), `docs_check --check` + `--commits` e `code_index --check`. Relato curto em `docs/draw-path-plan.md` (**`32.106`**) e 1 linha em `docs/history/validation-log.md`.
