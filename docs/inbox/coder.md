# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Fila liberada:** retirada de `EDEN_UNIFORM_CENSUS` (UB0), depois HT3 (`staged`, 10.183 §2, aceito em 10.185).
A ordem da retirada de imagem e BW-F1 em `verify` foram aprovados como fatias em 10.188; despacho pelo planejador.
DC3-F2, U4 padrão, FN2-F1, GR1-F1 e UB2-A/B aguardam os deltas de 10.188.

**Esperam rodada pós `DC3-F2 + FN2-F1`:** `DC4b`, `IU1` (e `IU1-D1`); `DC4a` segue não liberado (`10.176` item 4).

**No `dev` (`909e178`):** leva 1, T1, T2, N1, N2+N2-F1, B1 (`on` padrão), B2, B2a, F1, Q1, W1 (`carry` padrão), E1–E3, U1–U4, FN1, FN2 (`4f073e52`, deadlock até `FN2-F1`), DC1–DC3+DC3-F1, UB0, UB1, HD1–HD2, HT1/HT2 retirados (`6e3efda5`), SB1–SB3, LR1 (`batch` padrão), IU1, GR1, BW1–BW2, QCW (`query_copy_wait`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

