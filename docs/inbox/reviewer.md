# Pedido em aberto ao revisor

1. **Dois deltas curtos em rodada única (`critical-path-study.md` 10.199):**
   - **`DC3F2-D3` (fecha `10.197`):** fechamento por guarda de escopo `noexcept` em `LiveImage::Retire` (+ rede de segurança idempotente `~LedgerWriter() noexcept` via `epoch_open`) mantendo `retire_epoch` par ao desenrolar sob `texture_cache.mutex`, conservando vivas as faixas interrompidas.
   - **`FN2-F1` `WaitForComposite` (fecha `10.198`):** `CompositeSwapSlot { remaining, registering, ready_inline }` sob a trava folha existente `request_swap_mutex` — se todas as fences zeram durante o registro (`registering == true`), `executer` só marca `ready_inline = true` (sem compor sob `guard` e sem enfileirar 2ª op) e o próprio lambda de registro executa `RunCompositeOnOwner` fora de `guard` antes de concluir `pending_composite_fence`; se alguma fence segue pendente (`registering = false`), `executer` usa `EnqueueComposite` (`TryPushFireAndForget` + `WakeForSyncWork`).

2. **Próximos diffs da fila já aprovada no codador (`docs/inbox/coder.md`):**
   `GR1-F1` em `verify` (`10.192`), `BW-F1` em `verify` (`10.188`), `UB2-A`/`UB2-B` (`10.192`), `HT3` (`10.185`); `DC3-F2` e `FN2-F1` entram na frente assim que `10.199` fechar. *(UB0 `7a64354e` e Dekker `1d0715d3` já aprovados no diff em `10.196`/`10.197`.)*

`U4` padrão espera o diff de `DC3-F2` e o re-par de cauda no Ocarina; `GR2` espera o teste integrado de rearmação de texturas (página inteira + leitura curta).
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
