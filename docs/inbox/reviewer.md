# Pedido em aberto ao revisor

1. **Delta final em rodada única (`critical-path-study.md` 10.209, fecha `UB2A-B3` de `10.208`):** adota integralmente a proposta de `10.208` só em `verify`/`pool-verify` (`0` custo em `on`/`pool`): `VerifyExternalWriteScope` ordena início (`++inflight_writers`) e fim (`--inflight_writers`) sob `verify_log_mutex` com a escrita em RAM fora da trava; no bind do keep, reserva `tmp_buffer` fora da trava, sob `verify_log_mutex` testa `inflight_writers != 0` (`inconclusive_incomplete_pub` sem comparar) ou executa `ReadBlockUnsafe` (verificado sem travas em `device_memory_manager.inc:541-579`) + `read_end_seq = seq` na mesma seção crítica, e compara fora da trava.
2. **Próximo diff:** `HT3` (`10.185`), assim que chegar ao `dev`.

Os seis diffs entregues (`UB0`, Dekker, `GR1-F1`, `DC3-F2`, `FN2-F1`, `BW-F1`) já passaram em `10.196`/`10.197`/`10.206`. O re-par de cauda no Ocarina é o próximo portão de `U4` padrão; `GR2` ainda espera o teste integrado de rearmação de texturas.
Páginas voláteis (`10.112`) aguardam F3 com os três bloqueios de `10.113`.
