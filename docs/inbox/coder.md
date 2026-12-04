# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos; conferir sempre regressão no caminho quente. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila liberada agora (`0 [B]` nos itens 1–2; seguir direto em `UB2-A` → `UB2-B`):**
1. **`UB2-A` (commit próprio) → `UB2-B` (commit próprio) (`10.187` §5 + `10.189` §4 + `10.191` §3 + `10.205` + `10.207` + `10.209`, aprovado em `10.210`):**
   - `UB2-A`: `NoteGuestWrite` → `NoteUniformWrite`; `NoteMappedGuestWriteChecked` com `GuardStable` envolvendo **escrita e enumeração** nos 4 pontos `SwizzleImage` + ramo de buffer de `PopAsyncFlushes` (conferir buracos esparsos + teste esparso + teste de remap durante enumeração); `kept_page_filter` 64 bits (`fetch_or(seq_cst)` na transição `0→1` antes de `ReadBlockUnsafe`) + tabela atômica *wait-free* de 64 entradas (Dekker `seq_cst` na publicação e na varredura lenta + fallback de `epoch`, **0 escritas compartilhadas** no descarte pelo filtro em `on`/`pool`); **`DrainQuietUniformWrites()` mantido na entrada de `BindHostGraphicsUniformBuffers(stage)` (`buffer_cache.h:2461`)**; retirar 9 `NoteExternalQuietUniformWrite` e manter 4 conservadores; em `verify`/`pool-verify` somente (`0` custo em `on`/`pool`), `VerifyWriteLog` sob `verify_log_mutex` ordenando início/fim de `VerifyExternalWriteScope`, `DrainQuietUniformWrites` (`stage_drain_seq`) e a cópia curta `ReadBlockUnsafe` + `read_end_seq` (`inflight_writers != 0` ⇒ `inconclusive_incomplete_pub` sem comparar; `tmp_buffer` e `VerifyKeptUniform` fora da trava). **Notas de `10.210`:** (`UB2A-D4`) checar `read_end_seq > stage_drain_seq && oldest_retained_seq > stage_drain_seq + 1` para `inconclusive_overflow` (+ teste de janela vazia com sobrescrita tardia); (`UB2A-D5`) manter formatação/saída de log (página sem mapa / desacordo no índice) fora de `verify_log_mutex`.
   - `UB2-B`: pool fixo de 64–128 fatias no mesmo tick por `(DAddr, size)` indexado por `UniformKeepPages`, despejo deixa vida do staging no `scheduler`, `pool-verify` em sombra; padrão fica em `on`.

**Pausado por 1 rodada de revisão (`critical-path-study.md` 10.212, fecha lacuna de `10.211`):**
- **`HT3` (`handle_table_read=staged`, `10.183` §2 + delta `10.212`):** `E` só coleta `slot.ht3_copies` (retendo `src` via `RetainCommandBuffer`) e aloca fatia `deferred=true` com RAII `FreeDeferred`; `R` em `PlayDraw` (antes de `texture_cache.mutex`) grava `vkCmdCopyBuffer` + barreira `TRANSFER_WRITE → HOST_READ`, chama `scheduler.WaitTick(scheduler.RecordingTick(), Reason::HandleTableRead)` e `InvalidateStaging(slice)`, lê em `prepare_buffer_table` e libera `FreeDeferred` no `SCOPE_EXIT`. *(Fica por último na fila após `UB2-A/B` e após o parecer de `10.212`.)*

**Esperam rodada pós `DC3-F2 + FN2-F1 + GR1-F1 + BW-F1 + UB2-A/B`:** `U4` padrão (re-par de cauda no Ocarina), `GR2` (teste integrado + `verify=0`), `BW3` (`self`), `DC4b`, `IU1` (e `IU1-D1`); `DC4a` segue não liberado (`10.176` item 4).

**Aprovados no diff em 10.206, com Windows pendente:** `GR1-F1` em `verify` (`cef42c45`, `10.201`), `DC3-F2` (`1c76d897`, `10.202`), `FN2-F1` (`f43c9dce`, `10.203`) e `BW-F1` em `verify` (`67b93a5f`, `10.204`).

**Entregues e aprovados no diff (`10.196`/`10.197`):** retirada UB0 (`7a64354e`) e ordem Dekker (`1d0715d3`). Usuário, 2026-12-03: build MSVC ao fim da fila.

**No `dev` (`5393bad`):** leva 1, T1, T2, N1, N2+N2-F1, B1 (`on` padrão), B2, B2a, F1, Q1, W1 (`carry` padrão), E1–E3, U1–U4, FN1, FN2+FN2-F1 (`f43c9dce`), DC1–DC3+DC3-F1+DC3-F2 (`1c76d897`), UB0 retirado (`7a64354e`), Dekker (`1d0715d3`), UB1, HD1–HD2, HT1/HT2 retirados (`6e3efda5`), SB1–SB3, LR1 (`batch` padrão), IU1, GR1+GR1-F1 (`cef42c45`), BW1–BW2+BW-F1 (`67b93a5f`), QCW (`query_copy_wait`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

