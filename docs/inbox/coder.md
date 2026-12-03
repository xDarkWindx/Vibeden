# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos; conferir sempre regressão no caminho quente. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila aprovada e despachada agora (planejador, 2026-12-03, `critical-path-study.md` 10.188–10.191), nesta ordem:**
1. **Retirada de `EDEN_UNIFORM_CENSUS`** (`UB0`, `AGENTS.md` 5.7: remover de `src/` e `docs/env-switches.md`).
2. **Ordem Dekker `seq_cst` da retirada de imagem (`page_ledger.h` + `render_thread.h`, `10.187` §1.1 + `10.189` §6, aprovado em `10.188`):** `posted_published` `seq_cst`, `RetireEpoch()` `seq_cst`, `LedgerWriter::Raise` sobe `retire_epoch` (`seq_cst`) **antes** de ler `RetirePosition()` (`seq_cst`), com `alignas(64)` em `next_number` (`render_thread.h:692`) e `retire_epoch` (`page_ledger.h:1084`), sonda de 2+ pacotes e mutante.
3. **`DC3-F2` + unificação de cobertura nos 3 memos (`rt_marked`, `rt_cache.Lookup` e memo `DC3-F2`, `10.189` §1, aprovado em `10.190`):** `LiveImagePages::All`, separação de tradução (`small_vector` com teto de crescimento, medir alocações no caminho frio) e cobertura (`confirmed_epoch` certificado por `All()` + rechecagem de `RetireEpoch()`; `GuardStable` e fallback de marcação incerta preservados em buracos/remap; sem confirmação, sobe `pending.Raise`), guarda de clear vazio em `TryPostClear`, casos (clear vazio + draw, `PlayDispatch` falhando sem registrar imagem, `rt_cache.Lookup`) e mutantes. *(Não trocar padrão do `U4` ainda: aguarda revisão do diff + par de cauda no Ocarina.)*
4. **`BW-F1` em `verify` (`10.187` §4 + fronteira `10.188`/`10.189` §5, aprovado em `10.188`; sem promover `self`):** `claimed_epoch` + `FoldPendingClaims()` (lê `target = ClaimedEpoch()` antes dos anéis e grava `folded_epoch = target`) em `OnOutermostTake`, `SynchronizeMemoized` (antes de `DirtyGenerationSum`) e `ForEachModifiedRange` (antes de `!cpu_hint`); revogação só em `changed = (word & ~keep) | (untracked_words[index] & clear_mask)`.
5. **`HT3` (`handle_table_read=staged`, `10.183` §2, aceito em `10.185`):** fica por último — assim que os 3 ajustes finais de `10.191` (`FN2-F1`, `GR1-F1`, `UB2-A/B`) voltarem aprovados do revisor, eles passam à frente do `HT3`.

**Parecer 10.192:** FN2-F1, GR1-F1 em `verify` e UB2-A/B aprovados no desenho; despacho pelo planejador.
**Esperam rodada pós `DC3-F2 + FN2-F1`:** `U4` padrão (re-par de cauda no Ocarina), `DC4b`, `IU1` (e `IU1-D1`); `DC4a` segue não liberado (`10.176` item 4).

**No `dev` (`663a7b6`):** leva 1, T1, T2, N1, N2+N2-F1, B1 (`on` padrão), B2, B2a, F1, Q1, W1 (`carry` padrão), E1–E3, U1–U4, FN1, FN2 (`4f073e52`, deadlock até `FN2-F1`), DC1–DC3+DC3-F1, UB0, UB1, HD1–HD2, HT1/HT2 retirados (`6e3efda5`), SB1–SB3, LR1 (`batch` padrão), IU1, GR1, BW1–BW2, QCW (`query_copy_wait`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

