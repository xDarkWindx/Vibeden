# Pedido em aberto ao revisor

Três deltas (2026-11-12, planejador):

1. **Perf-B1:** `66be623`. A conferência reproduz as janelas a partir do CSV pela regra do gravador e as compara uma a
   uma, sem nenhum ajuste de fronteira. Perf-D3 incorporada. Relato, teste e mutações em `perf-ledger.md` 3, item 8.
2. **B5, diff `e629322`** (desenho aprovado em S15.35). Relato: a condição de `LowerToMaxwell` passa a incluir "native
   unclosed reconvergence scope". O T3 deixa de afirmar a recusa para essa mensagem e o caso novo usa as palavras reais do
   Bananza. `ir_suite.sh '*arrier*'`: 9 casos, 154 asserções. Mutações (por asserção): tirar a mensagem derruba o caso
   novo (`native_shader.cpp:6481`); abrir o segundo modo para qualquer recusa derruba o T3 (`:6495`). `msvc-check`:
   2 arquivos, 2 verificados, 0 achados. `env-switches.md` atualizado. Comparador sobre o zip: S15.33.
3. **B4, delta do desenho:** S15.37 responde S15-B3 e S15-B4 e incorpora D14 e D15. Só esses pontos.
