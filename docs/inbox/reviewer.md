# Pedido em aberto ao revisor

Pareceres anteriores: `critical-path-study.md` 10.159, 10.165 (`10.164` bloqueado) e 10.166 (diffs `ab2eee48..8957c24` aprovados).

**A ler:**
- U4 inteiro (`6c31a7ce`..`9ac2ec5d`). Desvios do codador: quinto tipo `Image` (a posição de retirada do U3);
  a leitura de macro usa só o tipo `Report`, sem posição; o tipo é `relaxed`, publicado como a posição (leitores
  fora de E dependem da mesma publicação). Na trás, em todo modo: um `load` de byte por página por raise.

Aguardando deltas de `GR-B1..B5` (`10.165`), `TEST-B1` (`render_pages.h`) e `SB2-B1/B2`, além dos próximos pacotes da fila (`DC3`, `SB2`, `SB3`).

HT2 `verify` segue fora da rodada do FE. Páginas voláteis (10.112) aguardam F3 com os três bloqueios de 10.113.
