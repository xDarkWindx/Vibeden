# L4 onda 1: mutações e casos derrubados

**Nota posterior do revisor (plano 5.16, árvore `3166661`):** na rodada original o caso D1 terminava em
SIGSEGV em `ignore-alias` e `permissive-merge`, depois de asserções falhas, e o executor aceitava aborto.
**Corrigido (R1/R2, ver 5.15.3):** D1 usa `REQUIRE` antes de indexar; o executor só aceita falha normal de
asserção (relatório XML). **Rodada repetida depois da correção: as mesmas 35 listas abaixo, 182 combinações,
todas por falha normal de asserção**, controle 0/40. O texto abaixo é o relato original, com as listas
confirmadas.

Executado em 2026-11-07, sobre a implementação de `d00ff60` / `43bb89d` / `e92b467`.
Resultado e limites em `../l4-policy-design.md` 5.15. Os fontes de produção nunca foram
mutados: só cópias em `/tmp`, precedendo `src/` no include path. Cada mutação exigiu
alteração aplicada, compilação com `-Werror`, seleção de um caso e falha de asserção.
Sobrevivência, erro de compilação e seleção vazia encerram o script com erro.

Duas execuções completas: a primeira com 34 mutações, a segunda com a mutação independente
do wrapper de merge (`merge-wrapper-old-getenv`). Cada uma teve controle sem mutação:
**0/40** casos falharam, cada caso em processo próprio. Cada mutação rodou os mesmos
**40 casos**, um a um: 38 puros e dois processos dedicados, num total de **1400** execuções
mutadas e **80** de controle. As 35 compilaram e foram derrubadas.

Os rótulos dos processos abaixo significam:

- `real Policy grain64 + merge off`: o caso `policy process: externally expected session values`,
  com apenas `EDEN_POLICY=held_write_grain=legacy-64,held_write_merge=off` entre os inputs L4;
  esperados externos literais: 64 B, merge off, origem Policy, zero erros.
- `shared capture / D2 / two TUs`: o caso `policy process: shared capture D2 across translation units`,
  num processo novo com apenas `EDEN_DIRTY_GRAIN=64`; primeiro acesso via grão, alteração do
  ambiente, primeiro consumo da junção e construção de outro gerenciador. Snapshot original
  e identidade entre duas unidades de tradução são obrigatórios.

Uma tentativa preliminar de `ignore-alias` com atribuição direta de `nullopt` gerou um
`-Wmaybe-uninitialized` do GCC e **não contou**. Foi refeita ignorando a chave original em
favor de uma chave ausente, compilou e derrubou os casos listados. Ajustes preliminares de
seleção/resumo do Catch2 também não contam como execuções aceitas.

## `alias-over-policy` — 1/40 casos derrubam

- `policy: conflicting alias is overridden with warning`

## `default-over-alias` — 10/40 casos derrubam

- `policy: grain aliases select both implemented modes`
- `policy: merge aliases are exact 0 and 1`
- `policy: conflicting alias is overridden with warning`
- `policy: bad transaction rolls back to aliases`
- `policy: invalid grain alias preserves valid merge alias`
- `policy: invalid merge alias preserves valid grain alias`
- `policy legacy: grain effect and text are byte identical`
- `policy legacy: merge D1 class and strict diagnostics`
- `policy messages: alias selection and preference`
- `shared capture / D2 / two TUs`

## `ignore-policy` — 25/40 casos derrubam

- `policy: transaction selects typed grain and merge`
- `policy: conflicting alias is overridden with warning`
- `policy: agreeing alias remains Policy with info`
- `policy grammar: empty variable`
- `policy grammar: empty middle item`
- `policy grammar: trailing comma`
- `policy grammar: missing equal`
- `policy grammar: unknown name`
- `policy grammar: unknown mode`
- `policy grammar: repeated name`
- `policy grammar: repeated agreeing name`
- `policy grammar: spaces are rejected`
- `policy grammar: case is exact`
- `policy grammar: obsolete experimental name`
- `policy grammar: extra equal`
- `policy: bad transaction rolls back to aliases`
- `policy: transaction reports every rejected item`
- `policy: invalid grain alias and valid Policy have separate provenance`
- `policy: invalid merge alias and valid Policy have separate provenance`
- `policy: snapshot owns reader values and errors`
- `policy requires: complete candidate accepts both textual orders`
- `policy requires: violation rolls back entire transaction`
- `policy messages: Policy provenance and new grain text`
- `policy messages: rejected alias stays ERROR with a Policy override`
- `real Policy grain64 + merge off`

## `ignore-alias` — 15/40 casos derrubam

- `policy: grain aliases select both implemented modes`
- `policy: merge aliases are exact 0 and 1`
- `policy: conflicting alias is overridden with warning`
- `policy: agreeing alias remains Policy with info`
- `policy: bad transaction rolls back to aliases`
- `policy: invalid grain alias preserves valid merge alias`
- `policy: invalid merge alias preserves valid grain alias`
- `policy: invalid grain alias and valid Policy have separate provenance`
- `policy: invalid merge alias and valid Policy have separate provenance`
- `policy: snapshot owns reader values and errors`
- `policy legacy: grain effect and text are byte identical`
- `policy legacy: merge D1 class and strict diagnostics`
- `policy messages: alias selection and preference`
- `policy messages: rejected alias stays ERROR with a Policy override`
- `shared capture / D2 / two TUs`

## `accept-unknown-name` — 3/40 casos derrubam

- `policy grammar: unknown name`
- `policy grammar: case is exact`
- `policy: transaction reports every rejected item`

## `accept-unknown-mode` — 7/40 casos derrubam

- `policy grammar: unknown mode`
- `policy grammar: spaces are rejected`
- `policy grammar: obsolete experimental name`
- `policy grammar: extra equal`
- `policy: bad transaction rolls back to aliases`
- `policy: transaction reports every rejected item`
- `policy: snapshot owns reader values and errors`

## `accept-repeated-name` — 3/40 casos derrubam

- `policy grammar: repeated name`
- `policy grammar: repeated agreeing name`
- `policy: transaction reports every rejected item`

## `accept-empty-item` — 4/40 casos derrubam

- `policy grammar: empty variable`
- `policy grammar: empty middle item`
- `policy grammar: trailing comma`
- `policy: transaction reports every rejected item`

## `accept-trailing-comma` — 2/40 casos derrubam

- `policy grammar: trailing comma`
- `policy: transaction reports every rejected item`

## `accept-missing-equal` — 1/40 casos derrubam

- `policy grammar: missing equal`

## `partial-transaction` — 5/40 casos derrubam

- `policy grammar: empty middle item`
- `policy grammar: trailing comma`
- `policy grammar: repeated agreeing name`
- `policy: bad transaction rolls back to aliases`
- `policy requires: violation rolls back entire transaction`

## `bad-alias-resets-others` — 1/40 casos derrubam

- `policy: invalid merge alias preserves valid grain alias`

## `ignore-requires` — 1/40 casos derrubam

- `policy requires: violation rolls back entire transaction`

## `eager-requires` — 2/40 casos derrubam

- `policy requires: complete candidate accepts both textual orders`
- `policy requires: violation rolls back entire transaction`

## `metadata-accept-invalid-defaults` — 1/40 casos derrubam

- `policy metadata: invalid defaults modes and references are rejected`

## `ignore-Settings-at-start` — 1/40 casos derrubam

- `policy messages: second game changes observations and Settings only`

## `ignore-boundary` — 1/40 casos derrubam

- `policy metadata: unsupported boundary yields no snapshot`

## `grain-default-64` — 16/40 casos derrubam

- `policy: defaults and production metadata`
- `policy grammar: empty variable`
- `policy grammar: empty middle item`
- `policy grammar: trailing comma`
- `policy grammar: missing equal`
- `policy grammar: unknown name`
- `policy grammar: unknown mode`
- `policy grammar: repeated name`
- `policy grammar: repeated agreeing name`
- `policy grammar: spaces are rejected`
- `policy grammar: case is exact`
- `policy grammar: obsolete experimental name`
- `policy grammar: extra equal`
- `policy: invalid grain alias preserves valid merge alias`
- `policy legacy: grain effect and text are byte identical`
- `policy messages: exact default block and levels`

## `merge-default-off` — 19/40 casos derrubam

- `policy: defaults and production metadata`
- `policy grammar: empty variable`
- `policy grammar: empty middle item`
- `policy grammar: trailing comma`
- `policy grammar: missing equal`
- `policy grammar: unknown name`
- `policy grammar: unknown mode`
- `policy grammar: repeated name`
- `policy grammar: repeated agreeing name`
- `policy grammar: spaces are rejected`
- `policy grammar: case is exact`
- `policy grammar: obsolete experimental name`
- `policy grammar: extra equal`
- `policy: bad transaction rolls back to aliases`
- `policy: invalid merge alias preserves valid grain alias`
- `policy legacy: merge D1 class and strict diagnostics`
- `policy messages: exact default block and levels`
- `policy messages: rejected alias stays ERROR with a Policy override`
- `shared capture / D2 / two TUs`

## `reverse-grain-projection` — 24/40 casos derrubam

- `policy: defaults and production metadata`
- `policy: grain aliases select both implemented modes`
- `policy: transaction selects typed grain and merge`
- `policy: conflicting alias is overridden with warning`
- `policy grammar: empty variable`
- `policy grammar: empty middle item`
- `policy grammar: trailing comma`
- `policy grammar: missing equal`
- `policy grammar: unknown name`
- `policy grammar: unknown mode`
- `policy grammar: repeated name`
- `policy grammar: repeated agreeing name`
- `policy grammar: spaces are rejected`
- `policy grammar: case is exact`
- `policy grammar: obsolete experimental name`
- `policy grammar: extra equal`
- `policy: bad transaction rolls back to aliases`
- `policy: invalid grain alias preserves valid merge alias`
- `policy: invalid merge alias preserves valid grain alias`
- `policy: invalid grain alias and valid Policy have separate provenance`
- `policy legacy: grain effect and text are byte identical`
- `policy messages: Policy provenance and new grain text`
- `real Policy grain64 + merge off`
- `shared capture / D2 / two TUs`

## `permissive-merge` — 3/40 casos derrubam

- `policy: invalid merge alias preserves valid grain alias`
- `policy: invalid merge alias and valid Policy have separate provenance`
- `policy legacy: merge D1 class and strict diagnostics`

## `session-rereads` — 1/40 casos derrubam

- `shared capture / D2 / two TUs`

## `session-private-per-TU` — 2/40 casos derrubam

- `real Policy grain64 + merge off`
- `shared capture / D2 / two TUs`

## `wrong-effective-origin` — 2/40 casos derrubam

- `policy messages: Policy provenance and new grain text`
- `policy messages: rejected alias stays ERROR with a Policy override`

## `wrong-classification` — 2/40 casos derrubam

- `policy messages: exact default block and levels`
- `policy messages: Policy provenance and new grain text`

## `missing-mitigation-note` — 2/40 casos derrubam

- `policy messages: exact default block and levels`
- `policy messages: Policy provenance and new grain text`

## `error-as-info` — 14/40 casos derrubam

- `policy grammar: empty variable`
- `policy grammar: empty middle item`
- `policy grammar: trailing comma`
- `policy grammar: missing equal`
- `policy grammar: unknown name`
- `policy grammar: unknown mode`
- `policy grammar: repeated name`
- `policy grammar: repeated agreeing name`
- `policy grammar: spaces are rejected`
- `policy grammar: case is exact`
- `policy grammar: obsolete experimental name`
- `policy grammar: extra equal`
- `policy: bad transaction rolls back to aliases`
- `policy requires: violation rolls back entire transaction`

## `omit-observed-variable` — 2/40 casos derrubam

- `policy messages: observed raw includes rejected implemented experiment`
- `policy messages: raw empty and trailing space keep observation order`

## `change-legacy-line` — 3/40 casos derrubam

- `policy: invalid grain alias and valid Policy have separate provenance`
- `policy legacy: grain effect and text are byte identical`
- `policy messages: Policy provenance and new grain text`

## `alias-announced-as-policy` — 1/40 casos derrubam

- `policy messages: alias selection and preference`

## `hide-rejected-alias-error` — 1/40 casos derrubam

- `policy messages: rejected alias stays ERROR with a Policy override`

## `grain-wrapper-old-getenv` — 1/40 casos derrubam

- `real Policy grain64 + merge off`

## `grain-value-wrapper-old-getenv` — 2/40 casos derrubam

- `real Policy grain64 + merge off`
- `shared capture / D2 / two TUs`

## `default-manager-bypasses-registry` — 2/40 casos derrubam

- `real Policy grain64 + merge off`
- `shared capture / D2 / two TUs`

## `merge-wrapper-old-getenv` — 2/40 casos derrubam

- `real Policy grain64 + merge off`
- `shared capture / D2 / two TUs`
