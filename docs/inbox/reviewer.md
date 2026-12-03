# Pedido em aberto ao revisor

1. **Delta curto em rodada única (`critical-path-study.md` 10.205, fecha lacuna de `10.204` em `UB2-A`):** manter `DrainQuietUniformWrites()` *wait-free* na entrada de cada estágio (`BindHostGraphicsUniformBuffers(stage)`, `buffer_cache.h:2461`), fixar a linearização de escritas externas por estágio + Dekker `seq_cst` na varredura lenta dos 64 slots, e definir a classificação exata de `verify` via `verify_pub_seq` / `verify_bucket_seq[64]` (`<= stage_pub_before` ⇒ `missed_invalidation`, `> stage_pub_before` em balde intersectado ou época global ⇒ `concurrent_external_write`; zero leituras/escritas em modo `on`/`pool`).

2. **Quatro diffs entregues aguardando revisão (já no `dev`, `0` achados no `msvc-check`):**
   - `cef42c45`: `GR1-F1` em `verify` (`10.201`).
   - `1c76d897`: `DC3-F2` + época par/ímpar (`10.202`).
   - `f43c9dce`: `FN2-F1` (`10.203`).
   - `67b93a5f`: `BW-F1` em `verify` (`10.204`).

3. **Próximos diffs da fila:** `HT3` (`10.185`, liberado no codador) e `UB2-A`/`UB2-B` (assim que `10.205` aprovar). *(UB0 `7a64354e` e Dekker `1d0715d3` já aprovados em `10.196`/`10.197`.)*

`U4` padrão espera o diff de `DC3-F2` e o re-par de cauda no Ocarina; `GR2` espera o teste integrado de rearmação de texturas (página inteira + leitura curta).
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
