# Pedido em aberto ao revisor

Pareceres anteriores em `critical-path-study.md` 10.159, 10.165, 10.166, 10.177, 10.183 e 10.186.
O HT3 de 10.183 §2 foi aceito em 10.185 §2.

**Em revisão agora (rodada única de contrato, planejador 2026-12-03, `critical-path-study.md` 10.187):**
1. **`DC3-F2` (`10.187` §1, lacuna `page_ledger.h:1200` relatada pelo codador):** ordenação Dekker `seq_cst` de `RetireEpoch` antes de `RetirePosition()` em `LedgerWriter::Raise` + `posted_published` (`seq_cst`), e `armed_packet` no memo `DC3-F2` (também protege `NoteRenderTargets` antes de `U4` virar padrão).
2. **`FN2-F1` (`10.187` §2, fecha `FN2F1-B1` e `[D]`):** `executer` sob `guard` só enfileira `RunCompositeOnOwner` em `sync_ops` + `WakeForSyncWork()` (não-bloqueante, `block=false`), mantendo `PostFenceOnBack` antes de `EndPostedPacket` (ordem guest-antes-de-host intacta, 0 trava/checagem no caminho quente) e cobrindo `num_fences == 0` (`direct`).
3. **`GR1-F1` (`10.187` §3, fecha `GR1F1-B1` e `[D]`):** `RasterizerDownloadArea::clean_for_disarm` só `true` com área confirmada sem marca GPU remanescente (inclusive pós-`FinishRead`); desarme movido para depois de `OnCPURead` via `DisarmReadTrapsIfUnchanged` sob `read_trap_mutex` (núcleos e serviços); sem desarme em hit de `current_area`.
4. **`BW-F1` (`10.187` §4, fecha `BWF1-B1` e `[D]`):** `claimed_epoch` + `FoldPendingClaims()` (1 branch em `verify` e sem claims; drena anel por núcleo) no `OnOutermostTake`, em `SynchronizeMemoized` (antes de `DirtyGenerationSum`) e em `ForEachModifiedRange` (antes de `!cpu_hint`); revogação restrita a `changed = (word & ~keep) | (untracked & clear_mask)` (cobre `Untracked`/`CachedCPU`, zero SWAR em buffers limpos).
5. **`UB2` (`10.187` §5, fecha `UB2-B2` e `[D]`):** Fatia A (`NoteGuestWrite` chama `NoteUniformWrite`; `NoteExternalUniformWrite` com anel/leaf-mutex + fallback `epoch` em `FinishCounterReport`, `CounterReportAt` e `kepler_compute` `add_release`; auditoria exata dos 13 sítios de `NoteExternalQuietUniformWrite`, retirando 9 e mantendo 4 conservadores) e Fatia B (pool de fatias por `(DAddr, size)` no mesmo tick com `pool-verify` em sombra).

**Aguardando diffs da fila já aprovada:** retirada de `EDEN_UNIFORM_CENSUS` (`UB0`) e `HT3` (`staged`, `10.183` §2).
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
