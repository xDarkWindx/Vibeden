# Pedido em aberto ao codador

Implementar e verificar os 2 itens aprovados do **Lote 2 (`docs/draw-path-plan.md` 32.30, aprovado sem `[B]` em `32.31`)**, em **2 commits independentes** nesta ordem (**pular `PD2-E5-I1`**, conforme `[D] PD2-E5-I1-D1`):

1. **`BC-U1` — Reuso de UBO stream (`uniform_stream_reuse=off|on|verify`, padrão `on` no `dev`, exato `off`):**
   - Cabeçalho puro `src/video_core/buffer_cache/uniform_stream_reuse.h` (membro de `BufferCache<P>`, zero estado global, sob `buffer_cache.mutex`; `NumPrivate = 5 * 18` + `256 * 2`, `MaxBytes = 4096`, `make_unique_for_overwrite`).
   - `StreamEpoch() = scheduler.CurrentTick()`; in-place `memcmp` dentro de 1 página de 4 KiB; em miss (ou cruzando página), 1 cópia do guest para `Copy` e daí para `BindMappedUniformBuffer`; miss-streak 8 → bypass 64 → reavalia.
   - `vk_buffer_cache.h`: `StreamUniformRef`, `LastStreamUniformRef()`, `RebindStreamUniform(ref, size)`, `StreamEpoch()`; guarda `if constexpr` para OpenGL. *(Dica `[D] BC-U1-D1`: pode cobrir também o caminho `IsBank` de tabelas raiz se ficar limpo.)*
   - Política L4 `uniform_stream_reuse=off|on|verify` (`policy.h`, `env-switches.md`), contadores atrás de `BackStats::Enabled()` (`hits`, `misses`, `direct_skips`, `bytes_saved`, `verify_mismatches`).
   - Testes + mutantes no cabeçalho puro (`frame-stats-harness` + `policy-harness`).

2. **`BC-G1` — Memo exato de atualização e sincronização de geometria (`geometry_bind_memo=off|on|verify`, padrão `on` no `dev`, exato `off`):**
   - Cabeçalho puro `src/video_core/buffer_cache/geometry_binding_memo.h` (membro de `BufferCache<P>`, sob `buffer_cache.mutex`).
   - `UpdateMemo` (33 slots): chave `{binding_epoch, map_generation, address_space_id, gpu_addr_begin, gpu_addr_end_or_size, enable}`; `binding_epoch` sobe em `CreateBuffer`/`DeleteBuffer`; `CommandMapGeneration()` estável antes e igual depois (`C3-B3`); `array.enable == 0` retorna `NULL_BINDING` direto.
   - `SyncMemo` (33 slots): `WordManager::dirty_gen` incrementado nos 3 sites de `cpu_hint = true` (`ChangeRegionState` `CPU`/`CachedCPU`, `FlushCachedWrites`); `MemoryTrackerBase::DirtyGenerationSum(addr, size, out_sum)` sem criar managers; chave inclui `buffer_id` + `binding_epoch`; desligado em GPU High/Accurate.
   - Política L4 `geometry_bind_memo=off|on|verify` (`policy.h`, `env-switches.md`), contadores atrás de `BackStats::Enabled()` (`update_hits`, `update_misses`, `sync_hits`, `sync_misses`, `verify_mismatches`).
   - Testes + mutantes no cabeçalho puro e `WordManager::dirty_gen` (`frame-stats-harness` + `policy-harness`).

**Verificação obrigatória:** `frame-stats-harness` (O2 + ASan/UBSan + TSan), `policy-harness`, mutantes cobrindo o código tocado (100% mortos), `sh tools/msvc-check/run.sh 641d9ef2`, `docs_check --check`, `docs_check --commits 641d9ef2..HEAD`, `code_index --check`, relato em `draw-path-plan.md` 32.33 e linha em `validation-log.md`.



