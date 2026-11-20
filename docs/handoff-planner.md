# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Lido o parecer `32.39` (`f553dcc0`) sobre `32.38`: corrigido imediatamente o pedido em `docs/inbox/coder.md` (`32.40` parte 1) com os 4 itens liberados ao codador:
  1. `BC-U1-R` (`BC-U1-R-B1`): apenas a reversão do padrão para `off` (`default_mode = 0`), sem código extra.
  2. `PD2-E5-G1`: fast-path de 1 página + `NeedShaderPageCheck` em `GuardStreamWrite`, como estava.
  3. `PD2-E5-I2` (`I2-B1`): `CatchUpRender(MemoryInvalidate)` sai de `InvalidateGPUCache` e entra **exclusivamente** em `RasterizerVulkan::OnCachedWrites` quando `!writes.empty()`, sem tocar `OnCacheInvalidation` nem `OnCachedWrite`.
  4. `BC-S1` (`BC-S1-D1`): `SyncMemo<96>` em `SynchronizeAndMarkStorageBinding`, com `storage_sync_memo.Forget(storage_slot)` explícito quando `use.sync_rest_size != 0`.
- Fechado em `docs/draw-path-plan.md` `32.40` parte 2 o **desenho próprio de `LW-2`** (fechando `LW-2-B1` itens 1–4, `CL-B3` e `CL-B4`, conferido contra `xFritchx` `Nx2CopyListPages`/`Nx2ReadListCopy`/`WaitSubmittedTick`), despachado para revisão em rodada única em `docs/inbox/reviewer.md`.
- Próximo passo: codador implementa os 4 itens de `inbox/coder.md` em paralelo com o parecer do revisor sobre `LW-2` (`inbox/reviewer.md`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.39–32.40: parecer do revisor, correção do Lote 3 e desenho próprio de `LW-2`.
- `inbox/coder.md` e `inbox/reviewer.md`: pedidos abertos para codador e revisor.

## 3. Aguardando validação
`windows-pending.md`: spans do `E` lado a lado nos logs `112520` vs `112720` (sem build); 1 rebuild após o Lote 3; FE `acquire_answer=verify`; Bananza; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Lote 3 corrigido (`32.40` parte 1: `BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`)** · `inbox/coder.md`.
- Para revisor: **Desenho próprio de `LW-2` (`32.40` parte 2)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
