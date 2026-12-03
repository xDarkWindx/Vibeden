# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos; conferir sempre regressão no caminho quente. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila despachada e liberada agora (`0 [B]` nos itens 1–5; não esperar parado pelo `DC3-F2`):**
1. **`FN2-F1` (`10.187` §2 + `10.189` §2 + `10.191` §1, aprovado em `10.192`):** `executer` sob `guard` chama `SyncRequests::TryPushFireAndForget` (numerada via `++last_fence`; **não reservar número quando recusada após `Stop`**) + `WakeForSyncWork()` (`SPSCQueue::WakeConsumer` sob `consumer.cv_mutex` + `FrontWake::SessionEvent().Notify()`); quando `PopOrWakeWait` devolve `Woken`, **liberar `consumer.cv_mutex` antes de despachar `TickWork()`** diretamente; ramo de canal suspenso testa `HasAuxWake()` **após `FrontWake::Arm()`**; `TryPostFence` mantém `PostFenceOnBack` antes de `EndPostedPacket`; cobre `num_fences == 0` (`direct`); testes passam pelas duas entradas e pelos dois caminhos de sono.
2. **`GR1-F1` em `verify` (`10.187` §3 + `10.189` §3 + `10.191` §2, aprovado em `10.192`; manter proteção de imagem em `GR1`):** retirar `if (image.info.forced_flushed) return;` em `ArmImageReadTraps`; confirmar `!IsRegionGpuModified` pós-`DownloadMemory` ainda sob `texture_cache.mutex` e pós-`FinishRead` sob `buffer_cache.mutex`; `preemtive` só marca `clean_for_disarm` com `!texture_area.has_value()` e buffer limpo; desarme (buffers) via `DisarmReadTrapsIfUnchanged` sob `read_trap_mutex` (núcleos e serviços), sem desarme no acerto em `current_area`; testes exercitam re-armação de imagem e geração antiga. *(Sem promover `GR2`: aguarda `verify=0` e teste integrado de página inteira + leitura curta ao lado de textura.)*
3. **`BW-F1` em `verify` (`10.187` §4 + fronteira `10.188`/`10.189` §5, aprovado em `10.188`; sem promover `self`):** `claimed_epoch` + `FoldPendingClaims()` (lê `target = ClaimedEpoch()` antes dos anéis e grava `folded_epoch = target`) em `OnOutermostTake`, `SynchronizeMemoized` (antes de `DirtyGenerationSum`) e `ForEachModifiedRange` (antes de `!cpu_hint`); revogação só em `changed = (word & ~keep) | (untracked_words[index] & clear_mask)`.
4. **`UB2-A` (commit próprio) → `UB2-B` (commit próprio) (`10.187` §5 + `10.189` §4 + `10.191` §3, aprovado em `10.192`):**
   - `UB2-A`: `NoteGuestWrite` → `NoteUniformWrite`; `NoteMappedGuestWriteChecked` com `GuardStable` envolvendo **escrita e enumeração** nos 4 pontos `SwizzleImage` + ramo de buffer de `PopAsyncFlushes` (**conferir se a escrita também pula buracos esparsos** + teste esparso + teste de remap durante enumeração); `kept_page_filter` 64 bits (`fetch_or(seq_cst)` na transição `0→1` antes de `ReadBlockUnsafe`) + tabela atômica *wait-free* de 64 entradas (`CAS` + fallback de `epoch`, **0 escritas compartilhadas** no descarte pelo filtro no braço normal); `DrainQuietUniformWrites` 1× por draw; retirar 9 `NoteExternalQuietUniformWrite` e manter 4 conservadores; `verify` separa `concurrent_external_write` (só faixa que intersecta) de `missed_invalidation`.
   - `UB2-B`: pool fixo de 64–128 fatias no mesmo tick por `(DAddr, size)` indexado por `UniformKeepPages`, despejo deixa vida do staging no `scheduler`, `pool-verify` em sombra; padrão fica em `on`.
5. **`HT3` (`handle_table_read=staged`, `10.183` §2, aceito em `10.185`):** último dos já aprovados.

**DC3-F2 aguarda o fechamento de DC3F2-D3 (10.197):** a época precisa conservar o significado par/ímpar mesmo se uma alocação falhar e o canal continuar. As outras entregas da fila podem seguir. U4 padrão mantém a revisão do diff e o par de cauda no Ocarina.

**Esperam rodada pós `DC3-F2 + FN2-F1 + GR1-F1 + BW-F1 + UB2-A/B`:** `U4` padrão (re-par de cauda no Ocarina), `GR2` (teste integrado + `verify=0`), `BW3` (`self`), `DC4b`, `IU1` (e `IU1-D1`); `DC4a` segue não liberado (`10.176` item 4).

**Entregues:** retirada UB0 (`7a64354e`, `10.193`) e ordem Dekker (`1d0715d3`, `10.194`). Usuário, 2026-12-03: build MSVC ao fim da fila.

**No `dev` (`a27965d`):** leva 1, T1, T2, N1, N2+N2-F1, B1 (`on` padrão), B2, B2a, F1, Q1, W1 (`carry` padrão), E1–E3, U1–U4, FN1, FN2 (`4f073e52`, deadlock até `FN2-F1`), DC1–DC3+DC3-F1, UB0 retirado (`7a64354e`), Dekker (`1d0715d3`), UB1, HD1–HD2, HT1/HT2 retirados (`6e3efda5`), SB1–SB3, LR1 (`batch` padrão), IU1, GR1, BW1–BW2, QCW (`query_copy_wait`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

