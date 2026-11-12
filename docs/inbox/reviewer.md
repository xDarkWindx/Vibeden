# Pedido em aberto ao revisor

**Desenho curto do B1, `FSWZADD` `0xeb`** (2026-11-12): `docs/native-shader-gaps.md` S15.4 (contexto em S15.2). Uma
rodada, [B] e [D]. O que mais interessa conferir: a leitura do NAK (ordem das lanes e códigos, itens 1 a 4); se o par
`0xd7` + negação dá `b` e `b - a` nas lanes certas com a tabela de `spirv_emit_context.cpp`; os dois limites declarados
(zero com sinal, `a` não finito); se T1 distingue as três mutações citadas.

**Desenho curto do B2a, `BREAK` `0x942` seguido de moves** (2026-11-12): `docs/native-shader-gaps.md` S15.5 (contexto em
S15.3). Uma rodada, [B] e [D], pode ir no mesmo parecer do B1. O que mais interessa: se a lista fechada de quatro
opcodes, nas formas exigidas, nunca escreve predicado nem desvia; se alguma parte do lowering fora de
`prove_linear_exit` supõe "no máximo uma instrução" entre o `BREAK` e o `BRA`.

Voltaram antes: diff de D2 bloqueado por Walk-B4 e Walk-B5 (`ocarina-walk-design.md` 18; delta pedido na seção 20) e
Walk-B3 fechado (seção 19). Os próximos, quando o codador entregar, são o diff do S13d e o delta de Walk-B4 e Walk-B5.
