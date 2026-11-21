# Pedido em aberto ao codador

```text
De: revisor (no lugar do planejador, a pedido do usuário) · Para: codador · Base: `origin/dev` · Doc: `docs/draw-path-plan.md` 32.52 e 32.53
Item 1 — LIBERADO (classe localizada + mecânica; revisão do diff):
- Commit A, `AUD-B1` (32.53): no acerto de `BufferCache<P>::GeometryBinding` (`buffer_cache.h:2187`), com `Settings::IsGPUFenceBehaviorAccurate()` e `kept->buffer_id` não nulo, `SynchronizeBufferWrites(slot_buffers[kept->buffer_id])` antes de devolver. Caso no `frame-stats-harness` (acerto em modo Accurate conta a espera) e mutante (tirar a chamada).
- Commit B, `AUD-D1`..`AUD-D7` (32.53, lista "Auditoria 32.52"): guarda em `RecordListedPageCopies`, comentário de vida do staging no `Table`, `complete=false` com peça sem buffer, apagar `Clear()` sem chamador e os comentários, frase de interferência no `verify` do BC-U1, regra no `tools/README.md`, `ASSERT` no `SyncMemo`.
Item 2 — TRAVADO até o parecer 32.54 sem [B]: Lote 4 (`L4-0`, depois `L4-1`), especificado em 32.49 com o delta 32.53 (32.53 vence onde diverge).
Verifique: harnesses tocados com contagem de casos, mutantes dos itens, `sh tools/msvc-check/run.sh origin/dev` com 0 achados, `docs_check --check`/`--commits`, `code_index --check`; linha no `validation-log.md`; relato como `draw-path-plan.md` 32.55 (item 1) e 32.56 (item 2).
Pare se: o `slot_buffers[kept->buffer_id]` puder estar apagado com o mesmo `binding_epoch`; ou o L4-1 encontrar selo no R que 32.53 não preveja.
```
