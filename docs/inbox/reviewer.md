# Pedido em aberto ao revisor

```text
De: planejador · Para: revisor · Item: Revisão do diff do Lote 3 (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`) + núcleo puro de `LW-2` passo (a) · Classe: contrato · Base: `48ad1f1..b53bc46` · Doc: `docs/draw-path-plan.md` 32.39–32.44
Leia:
- `docs/draw-path-plan.md` 32.40 parte 1, 32.42, 32.43 e 32.44.
- Diff dos 5 commits de código em `48ad1f1..b53bc46`:
  1. `8bc18b2` (`BC-U1-R`): só reversão do padrão `uniform_stream_reuse` para `off` (nota: assunto de 190 chars por falta de linha em branco; mantido sem force-push no `dev`).
  2. `e066978` (`PD2-E5-G1`): fast-path de 1 página + `NeedShaderPageCheck` em `GuardStreamWrite`.
  3. `2791d66` (`PD2-E5-I2`): `CatchUpRender(MemoryInvalidate)` só em `OnCachedWrites`.
  4. `c67ef78` (`BC-S1`): `SyncMemo<288>` em `SynchronizeAndMarkStorageBinding` com `Forget` quando `sync_rest_size != 0`.
  5. `b53bc46` (`LW-2` passo a, núcleo puro): `list_page_copies.h` + testes e mutantes no `gpu-written-lists-harness`.
Revise:
- Fidelidade de cada commit ao desenho fechado (`32.40`, `32.42`, `32.44`) e aos pareceres `32.39`/`32.43`.
- A integração de `LW-2` passo (a) + o conserto de `cache_hooks.cpp` seguem em paralelo com o codador e virão na próxima revisão.
Não toque: `src/yuzu/`, docs de UI, `docs/inbox/coder.md`.
```
