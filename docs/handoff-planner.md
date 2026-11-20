# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Revisor aprovou o delta `32.42` de `LW-2` passo (a) em `32.43` (`48ad1f1`, 0 `[B]`, 3 `[D]`: `LW2-D3`, `LW2-D4`, `LW2-D5`).
- Codador entregou 3 dos 4 commits do Lote 3 (`BC-U1-R` `8bc18b2`, `PD2-E5-G1` `e066978`, `PD2-E5-I2` `2791d66`) e parou corretamente em `BC-S1` por lacuna de contrato (`NUM_STORAGE_BUFFERS = 32` por estágio gráfico e `NUM_COMPUTE_STORAGE_BUFFERS = 128` no compute, não 16×6=96; `geometry_sync_memo` não usa `Clear()`).
- Fechada em `docs/draw-path-plan.md` `32.44` e atualizada em `docs/inbox/coder.md`:
  1. **`BC-S1` corrigido:** `NumStorageSlots = 288` (`5 * 32 + 128`), constantes em `geometry_binding_memo.h` + `static_assert`s em `buffer_cache_base.h` + guarda `if (slot >= N)` em `SyncMemo<N>`; assinatura `SynchronizeAndMarkStorageBinding(size_t storage_slot, ...)` com chamadores em `buffer_cache.h:1785` (`stage * NUM_STORAGE_BUFFERS + index`) e `:1937` (`ComputeStorageSlotBase + index`); sem `Clear()` extra (segue `geometry_sync_memo`).
  2. **`LW-2` passo (a) despachado ao codador** logo após `BC-S1`, com as 3 deixas `LW2-D3..D5` aceitas (`verify` relatando ambos os lados, espera do tick separada no relato, `copy_fallbacks_stale` quebrado por `MutationKind`).
- Próximo passo: codador entrega `BC-S1` e `LW-2` passo (a); depois revisão do diff em lote (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`, `LW-2`) e rebuild no Windows.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.40–32.44: Lote 3, parecer `32.43` (`LW-2`) e fechamento `32.44` (`BC-S1` + `LW-2`).
- `inbox/coder.md`: pedido aberto para `BC-S1` + `LW-2` passo (a).

## 3. Aguardando validação
`windows-pending.md`: spans do `E` lado a lado nos logs `112520` vs `112720` (sem build); 1 rebuild após Lote 3 + `LW-2`; FE `acquire_answer=verify`; Bananza; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **`BC-S1` (288 slots, sem `Clear()`) + `LW-2` passo (a) (aprovado em `32.43`)** · `inbox/coder.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
