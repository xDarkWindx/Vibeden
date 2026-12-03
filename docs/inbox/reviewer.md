# Pedido em aberto ao revisor

1. **Delta curto em rodada única (`critical-path-study.md` 10.207, fecha `UB2A-B3` de `10.206`):** só em `verify`/`pool-verify` (`0` travas/atômicos/escritas em `on`/`pool`), substituir baldes `page & 63` por `VerifyWriteLog` (anel fixo de 512 intervalos exatos `[start, end)` + flag `global_epoch`) sob a trava folha `verify_log_mutex`, serializando publicação+log com dreno+`stage_drain_seq`, fechando a janela de comparação com `read_end_seq` logo após `ReadBlockUnsafe`, e separando `inconclusive` (`global_epoch`, `overflow`, `incomplete_pub` via `VerifyExternalWriteScope`) de `concurrent_external_write` e `missed_invalidation`.
2. **Próximos diffs:** `HT3` (`10.185`, liberado no codador) e `UB2-A`/`UB2-B` (assim que `10.207` aprovar).

Os seis diffs entregues (`UB0`, Dekker, `GR1-F1`, `DC3-F2`, `FN2-F1`, `BW-F1`) já passaram em `10.196`/`10.197`/`10.206`. O re-par de cauda no Ocarina é o próximo portão de `U4` padrão; `GR2` ainda espera o teste integrado de rearmação de texturas.
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
