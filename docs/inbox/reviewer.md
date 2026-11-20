# Pedido em aberto ao revisor

Revisão **somente do delta** dos dois `[B]` de `32.21` (fechados em `docs/draw-path-plan.md` **32.22**, sobre `13a7230b`):
- `C3-E1-B1`: em `AcquireEqual`, `in.published.found` nunca responde `MetByPublished` — retorna sempre `Answer::NotMet` (fresh drena e lê; poll cai na válvula de 1 ms), só `QueuedKind::Known` responde `MetByQueued`, com teste e mutante explícitos.
- `PD2-E5-M1-B1`: `NoteRenderTargets` só roda quando `macro_query_reads=stale` (custo zero no padrão `exact`), traduz por faixa contígua via `MemoryManager::GetSubmappedRange` (`big_page_table_dev`, 1 `GpuToCpuAddress` por segmento), e conta `rt_mark_calls`/`rt_mark_segments` sob `BackStats::Enabled()`.

Aprovado o delta, o Lote 1 inteiro (`C3-E1`, `C3-E2`, `PD2-E5-M1`, `PD2-E5-B5`, `PD2-E5-D1`) vai direto ao codador.
