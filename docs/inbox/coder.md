# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30 e 2026-12-03: desserializar independente do ganho; não descartar boas mudanças estruturais nem que liberem gargalos irmãos; conferir sempre regressão no caminho quente. Todo pacote novo entra com o padrão no caminho de hoje (exceto commits de padrão explicitamente liberados) e leva as três linhas da terceira regra (10.156): travas novas, esperas novas, trabalho que entra na trás.

**Leva entregue:** D1, DMA, avisos de UBO, rearme GR1, hash e atrasos diagnósticos (10.221). Próxima ação do codador: atender ao delta da revisão. DC3 e HT3 aguardam diagnóstico por motivo. GR2 e BW3 aguardam os testes indicados em 10.221.

**No `dev` (`5393bad`):** leva 1, T1, T2, N1, N2+N2-F1, B1 (`on` padrão), B2, B2a, F1, Q1, W1 (`carry` padrão), E1–E3, U1–U4, FN1, FN2+FN2-F1 (`f43c9dce`), DC1–DC3+DC3-F1+DC3-F2 (`1c76d897`), UB0 retirado (`7a64354e`), Dekker (`1d0715d3`), UB1, HD1–HD2, HT1/HT2 retirados (`6e3efda5`), SB1–SB3, LR1 (`batch` padrão), IU1, GR1+GR1-F1 (`cef42c45`), BW1–BW2+BW-F1 (`67b93a5f`), QCW (`query_copy_wait`).

**Não despachar:** commits de padrão fora da fila. O supervisor não desenha.

