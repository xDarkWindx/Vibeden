# Pedido em aberto ao codador

Implementar e verificar o **micro-delta final de `BC3-B7` e `BC4-B1`** — **2 commits pequenos e compiláveis**, sobre `ee9614b`, conforme parecer `docs/draw-path-plan.md` **`32.109`** (`BC4-B2` já fechado e `BC4-D5` conferido):

1. **Commit 1 — `BC3-B7` (2 sítios restantes, `32.109`) + restaurar CRLF em `texture_cache.h`:**
   - Executar os ramos reais ou corpos extraídos do **download de textura (`src/video_core/texture_cache/texture_cache.h:1360`)** e de **`remap_const` (`src/video_core/engines/maxwell_dma.cpp:114`)** até o callback, conferindo endereço e extensão e garantindo por mutante que desativar cada aviso (`NoteMappedGuestWrite` / `NoteDirectGuestWrite`, inclusive comentando a chamada ou com `if (false)`) derrube a asserção (sem depender de checagem de substring em `keep_sites.py`).
   - **Restaurar CRLF** em `src/video_core/texture_cache/texture_cache.h` (`59c30638` converteu acidentalmente o arquivo de CRLF para LF; `AGENTS.md` 3 exige preservar CRLF).

2. **Commit 2 — `BC4-B1` (capacidade retida sob crescimento geométrico, `32.109`):**
   - Em `HandleTableCache::Fill` (`src/video_core/texture_cache/handle_table_cache.h`), garantir que **toda via comum** respeita `bytes.capacity() <= kMaxMultiWayBytes` (64 KiB) inclusive sob crescimento geométrico de `std::vector::assign` no STL do MSVC (`48 KiB → 56 KiB` não pode crescer para `72 KiB` em via comum; ex.: antes de `assign` em via comum com `view.size() > entry.bytes.capacity()`, reservar exatamente sem ultrapassar `kMaxMultiWayBytes` — ou trocar por vetor com capacidade exata `<= kMaxMultiWayBytes`).
   - Adicionar teste cobrindo substituições abaixo do cap cujo crescimento geométrico cruzaria `kMaxMultiWayBytes` (verificando `capacity() <= kMaxMultiWayBytes` em todas as vias comuns) + mutante derrubado por asserção.

**Verificação obrigatória (`AGENTS.md` 6):** harnesses afetados (`gpu-written-lists-harness`, `frame-stats-harness` e `tools/native-shader-harness/ir_suite.sh` em `O2` + `ASan/UBSan`), mutantes novos e tocados derrubados por asserção, `file src/video_core/texture_cache/texture_cache.h` confirmando `CRLF`, `sh tools/msvc-check/run.sh ee9614b` (0 achados), `docs_check --check` + `--commits` e `code_index --check`. Relato curto em `docs/draw-path-plan.md` (**`32.110`**) e 1 linha em `docs/history/validation-log.md`.
