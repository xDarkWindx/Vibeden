# Pedido em aberto ao revisor

1. **Revisão do diff do Bloco Crítico 2 (`RT-M1` + `PD2-WFI`)** — commits `8c6d838f` e `e5037e25` (relato em `docs/draw-path-plan.md` **`32.88`**, commit `2b4b3299`):
   - Conferir fidelidade ao desenho fechado (`32.72`, `32.73`, `32.76`, `32.78`, `32.81`, `32.82`), em especial `BC2-D2` (reuso do lookup em `RT-M1` sem esconder invalidação real ou build adiado; teste de trabalho do pacote atual em `R` no `PD2-WFI`) e **`BC3-D16`** (`GpuModified` dos destinos de WFI marcado em `E` via `ObtainCPUBuffer(..., MarkAsWritten)` + `MarkUsage` antes do próximo bind).
   - Conferir as 3 lacunas locais decididas em `32.88` (limite de 256 páginas distintas por janela, histórico de TFB entre canais até o WFI legado, e estágios Task/Mesh na barreira quando a extensão está disponível).

2. **Revisão de desenho em rodada única do Bloco Crítico 4 (`QC-1` + `TC-M1`)** em `docs/draw-path-plan.md` **`32.96`** (sobre `8f53535`; entra no codador **após** o Bloco Crítico 3 porque `QC-1` toca `fence_manager.h`; `PD2-COMPUTE` fica deliberadamente fora até o A/B dos Blocos 1–3 mostrar se `E` segue mais lento que `R`):
- **`QC-1` (`query_cache.h`, `fence_manager.h`, contrato):** elimina os `2,08%` de `R` em `operator new` sob `CounterReportAt` (perfil `103343`):
  1. `ReportOperation` nomeada de **48 B** (`<= 48 B` SBO do MSVC x64, `is_nothrow_move_constructible`, `is_trivially_copyable`), dropando apenas `streamer` (lido de `impl->streamers[stream_id]`, imutável após o construtor em `query_cache.h:132`, mantendo `pointer`/`pointer_timestamp`/`query_base` na thread produtora); construção movida para **depois** do retorno rápido de `Payload`.
  2. `FenceManager::OperationList = std::vector<std::function<void()>>` + pool reciclado `spare_operations` (`kMaxSpareLists=16`, `kMaxRetainedCapacity=4096`), com `clear()` fora de `guard` e devolução dentro do lock já existente em `ReleaseThreadFunc` (`0` travas novas).
- **`TC-M1` (`handle_table_cache.h`, `buffer_texture_record.h`, `compact_texture_table.h`, `vk_graphics_pipeline.h/.cpp`, `pipeline_helper.h`, localizada/contrato):** ataca os `8,36%` + parcela de `5,91%` de `R` (perfil `103343`):
  1. Corrige `cacheable` falso quando `source.size < desc.count * stride + max(offset, stride) + 8` usando `element_end` exato com soma saturada.
  2. `HandleTableCache<4>` (4 vias LRU por `&desc`, pré-filtro `CityHash64` antes de `memcmp`, cap `64 KiB` para multi-via, atualização in-place preservando `descriptor_cache` para `PatchCompactElements`, sem vetores mortos `handles`/`excluded` por slot, `thread_local` scratch seguro contra exceção em `InvalidExclusion`).
  3. `PrepareTableLayout` + `DecodeTableElementsFromBytes` içando validação de exclusões e `in_bounds_count` para fora do laço + leitura direta do span.
  4. `SlotMemo` compacto de `8 B`/entrada em `CompactTextureTable::Build` (`25 KiB` totais em L1d vs `91 KiB` hoje, fallback para `>= 32.768` elementos, teste de wrap `u16` em 65.536 builds).
