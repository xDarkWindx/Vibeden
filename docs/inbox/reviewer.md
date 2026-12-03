# Pedido em aberto ao revisor

Pareceres anteriores em `critical-path-study.md` 10.159, 10.165, 10.166, 10.177, 10.183, 10.186 e 10.188.
A ordem Dekker da retirada de imagem (`page_ledger.h`) e `BW-F1` em `verify` foram despachados ao codador (com a fronteira de dreno do futuro `BW3` já anotada em `10.189` §5).

**Em revisão agora (rodada única de fechamento, planejador 2026-12-03, `critical-path-study.md` 10.189):**
1. **`DC3F2-B1` (e `U4` padrão, `10.189` §1):** separa reaproveitamento de tradução da publicação de cobertura nos três memos (`rt_marked`, `rt_cache.Lookup` e memo `DC3-F2`); `confirmed_epoch` só fecha quando `LiveImagePages::All(segments)` confirma cobertura real (rechecando `RetireEpoch()`), caso contrário o acerto reusa a tradução e pula marcas sticky mas **sobe `pending.Raise`**; guarda de clear vazio em `TryPostClear`.
2. **`FN2F1-B1` (`10.189` §2):** `WakeForSyncWork()` via `SPSCQueue::WakeConsumer()` (`aux_wake` sob a trava folha `consumer.cv_mutex` dentro do predicado de `consumer.cv.wait`, **nunca** tocando `state.write_lock` nem `producer.cv_mutex`) + `FrontWake::SessionEvent().Notify()` consumido com pré-teste `HasAuxWake()` (`relaxed`); `SyncRequests::TryPushFireAndForget` próprio para apresentações, preservando fences esperáveis de `Push`.
3. **`GR1F1-B1` (`10.189` §3):** `clean_for_disarm` exige textura E buffer limpos — no ramo `preemtive=true` só é `true` se `texture_area == std::nullopt` (zero imagens `GpuModified`, nunca enganado por `forced_flushed=true`) e buffer limpo; no ramo `preemtive=false` exige `served && !texture_cache.IsRegionGpuModified && !buffer_cache.IsRegionGpuModified` sob as travas já mantidas.
4. **`UB2-B2` (`10.189` §4):** substitui a trava folha de `NoteExternalUniformWrite` por pré-filtro atômico `kept_page_filter` (64 bits, 0 bounce em ~95%+ dos reports) + tabela *wait-free* de 64 slots (`CAS` + fallback `epoch`) + `DrainQuietUniformWrites()` 1× por draw (não por estágio); cobre os **4 sítios** de `SwizzleImage` + `kepler_compute:370` com estabilidade de `CommandMapGeneration`; separa `concurrent_external_write` vs `missed_invalidation`.

**Aguardando diffs da fila despachada:** retirada de `EDEN_UNIFORM_CENSUS` (`UB0`), ordem Dekker `page_ledger.h`, `BW-F1` em `verify` e `HT3` (`staged`, `10.183` §2).
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
