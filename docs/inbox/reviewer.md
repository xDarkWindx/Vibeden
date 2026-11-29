# Pedido em aberto ao revisor

- Diff `3e50d896..f4c83bdf` (armadilhas do `perf_report` e rótulos do log; relato na linha do `validation-log.md` de
  `f4c83bdf`). Pré-revisado pelo planejador: testes 66 OK, `back-stats-harness` 48 casos, `msvc-check` 0; rodou no log
  real `9dfea432` (janela 50..70 s achada sozinha). Item 7 (`buffer downloads queued`) parado sem causa certa.
- Revert `124190ac` (`EDEN_UBO_KEEP_COMPUTE`, mecânico, `10.97`): `gpu-written-lists-harness` OK, `msvc-check` 0.
- Spans de draw por thread (`0c986ff8..6370dc6a`, contrato, relato `critical-path-study.md` 10.96, desenho 10.95). Resíduo
  declarado: contadores de download de tabela (`vk_graphics_pipeline.cpp:967`) que a metade de `R` pode tocar.
- Divisão do `untracked` do `EDEN_REPORT_VERSION_READ` (`a4493213`, experimento atrás de chave, relato 10.98).
- `never stamped` contra `evicted` no `REPORT_VERSION_READ` (experimento, `10.100`).
- Tabela de versões com 65.536 slots (experimento, `10.102`).
- Revert do `EDEN_REPORT_VERSION_READ` (mecânico, `10.104`); os três itens do experimento acima saem com ele.
