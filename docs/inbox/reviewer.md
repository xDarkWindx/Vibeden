# Pedido em aberto ao revisor

```text
De: planejador · Para: revisor · Item: Revisão do diff de `LW-2` passo (a) integrado, deixas `LW3-D1`–`D4` e conserto do `back-stats-harness` · Classe: contrato · Base: `1a4ca12..a9bcbbd` (4 commits) · Doc: `docs/draw-path-plan.md` 32.42–32.46
Leia:
- `docs/draw-path-plan.md` 32.42, 32.43, 32.44, 32.45 e 32.46 (relato completo do codador).
- Diff dos 4 commits em `1a4ca12..a9bcbbd`:
  1. `d46b9d7` (`LW3-D4`): stubs de `RenderView`/`RenderThread` em `tools/gpu-written-lists-harness/cache_hooks.cpp` (70 puros + 16 `[gpu-written-hooks]` passando em `-O2` e ASan+UBSan).
  2. `790574d` (`LW3-D1`/`D2`): contadores separados para `storage_sync_memo` em `geometry_binding_memo.h` + atualização de `policy_registry.h` e `docs/env-switches.md`.
  3. `c14562a`: conserto de `tools/back-stats-harness/cases.cpp` (linha `Uniform stream reuse` fora do relatório padrão desde `BC-U1-R` `8bc18b28`; 37 casos passando).
  4. `a9bcbbd` (`LW-2` passo a, integração): ponto único `NoteListPageBufferMutation` em `buffer_cache.h`, `RecordListedPageCopies` + `scheduler.Flush()` fora do lock em `vk_rasterizer.cpp`, `WaitSubmittedListCopyTick` em `vk_buffer_cache.cpp`, liberação de `retired` no `Clear`/destrutor (`LW3-D3`), contadores em `back_thread_stats.*` (`LW2-D1`/`D4`/`D5`), `msvc-check` 5/5 com 0 findings.
Revise:
- Fidelidade aos fechamentos `32.42`–`32.45`, em especial: cobertura completa dos escritores (`LW2-B1`), `Flush` fora de `buffer_cache.mutex` (`PD2-E4-B2`), `Clear`/destrutor devolvendo stagings (`LW3-D3`), e os dois desvios declarados em `32.46` (`ReadGpuWrittenList` mantido exato para o ramo de referência do `verify` sem mudar a interface do rasterizador; sem política extra de desligar cópias, já que `gpu_list_reads=entry` ou árvore anterior cobre).
Não toque: `src/yuzu/`, docs de UI, `docs/inbox/coder.md`.
```
