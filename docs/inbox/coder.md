# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila aprovada e despachada agora (planejador, 2026-12-03, `critical-path-study.md` 10.188 + 10.189), nesta ordem:**
1. **Retirada de `EDEN_UNIFORM_CENSUS`** (`UB0`, `AGENTS.md` 5.7: remover de `src/` e `docs/env-switches.md`).
2. **Ordem Dekker `seq_cst` da retirada de imagem (`page_ledger.h` + `render_thread.h`, `10.187` §1 item 1 + `10.189` §6, aprovado em `10.188`):** `posted_published` `seq_cst`, `RetireEpoch()` `seq_cst`, `LedgerWriter::Raise` sobe `retire_epoch` (`seq_cst`) **antes** de ler `RetirePosition()` (`seq_cst`), com `alignas(64)` em `next_number` (`render_thread.h:692`) e `retire_epoch` (`page_ledger.h:1084`) contra *false sharing*, sonda de 2+ pacotes e mutante. *(Só esta fatia; o memo `DC3-F2` e `U4` padrão esperam `10.189` §1.)*
3. **`BW-F1` em `verify` (`10.187` §4, aprovado em `10.188`; sem promover `self`):** `claimed_epoch` + `FoldPendingClaims()` em `OnOutermostTake`, `SynchronizeMemoized` (antes de `DirtyGenerationSum`) e `ForEachModifiedRange` (antes de `!cpu_hint`, já respeitando a regra de fronteira de `10.188`: ler a época antes de drenar e marcar só essa época como dobrada); revogação só em `changed = (word & ~keep) | (untracked_words[index] & clear_mask)` (cobre `Untracked`/`CachedCPU`, 0 revogações em buffers limpos).
4. **`HT3` (`handle_table_read=staged`, `10.183` §2, aceito em `10.185`):** fica por último — assim que os deltas de `10.189` (`DC3-F2`, `U4` padrão, `FN2-F1`, `GR1-F1`, `UB2-A/B`) voltarem aprovados do revisor, eles passam à frente do `HT3`.

**Parecer 10.190:** memo DC3-F2 aprovado no desenho para despacho pelo planejador. U4 padrão espera diff e cauda. FN2F1-B1, GR1F1-B1 e UB2-B2 esperam os ajustes de integração.
**Esperam rodada pós `DC3-F2 + FN2-F1`:** `DC4b`, `IU1` (e `IU1-D1`); `DC4a` segue não liberado (`10.176` item 4).

**No `dev` (`210477c`):** leva 1, T1, T2, N1, N2+N2-F1, B1 (`on` padrão), B2, B2a, F1, Q1, W1 (`carry` padrão), E1–E3, U1–U4, FN1, FN2 (`4f073e52`, deadlock até `FN2-F1`), DC1–DC3+DC3-F1, UB0, UB1, HD1–HD2, HT1/HT2 retirados (`6e3efda5`), SB1–SB3, LR1 (`batch` padrão), IU1, GR1, BW1–BW2, QCW (`query_copy_wait`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

