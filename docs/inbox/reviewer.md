# Pedido em aberto ao revisor

**Diff de D4 e D5** (2026-11-12): `3c7a9d3` (destino de cada `draw.end`) e `9e34611` (o que a espera forçada de fence
entrega); relato `docs/ocarina-walk-design.md` 31; pedido na seção 30. Localizada, diagnóstico sob
`BackStats::Enabled()`. O que mais interessa: o custo com tudo desligado e ligado no caminho do `draw.end` (~390 mil
por segundo no Ocarina: um `Enabled()` e um incremento sem atômico); que `ProcessDraw` e o acquire fazem o mesmo de
antes (o diff muda o valor de retorno de `ProcessDraw` e toca `fence_manager.h`, `query_cache.h` e, com CRLF,
`texture_cache.h`); a classificação "quieto".

Voltaram: B3 bloqueado por S15-B2 (aceito; desenho fechado em S15.21 com a heurística declarada, política e o caso do
braço com bits de handle válido) e B2b aprovado (fechado em S15.22 com D6 a D9). A conferência dos dois fechamentos é
na revisão dos diffs.
