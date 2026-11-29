# Pedido em aberto ao revisor

- **Partes sem chave dos experimentos das notas de patch** (`d688da94`, `f617a0c6`, `20fb747b`; os P1–P10 voltaram
  inteiros em `7982fd85`, árvore idêntica à de `20fb747b`). Pré-revisão do planejador, por leitura: (1)
  `PackAtDraw<false>` no `Fill`: o `delta` dele só chega ao `ApplyViewUpdate`, que usa `update.moved`
  (`vk_rasterizer.cpp:171–179`); o único `Apply` que lê `raised` recebe outro `delta`, empacotado completo (`:2768`,
  `:2786`). (2) `WfiSyncPages` em array plano com atalho da última página: a página só vira `last_page` depois de
  entrar, e a limpeza zera as duas (busca linear até 256). (3) `NoteRegion` sai cedo só depois de atualizar o
  alinhamento. (4) Slot de storage nulo pula o memo: `FindBuffer(0)` dá `NULL_BUFFER_ID` e `ResolveMultiRangeStorage`
  sai sem segmento com `gpu_addr` ou `size` zero, o mesmo resultado. Com as chaves desligadas sobram 128 KiB de
  contadores no cache de queries e dois `bool` por `ReportOperation`. `msvc-check` `91bb3dab..` 12/0;
  `frame-stats-harness` 561 casos nos três builds.

- Diff `3e50d896..f4c83bdf` (armadilhas do `perf_report` e rótulos do log; relato na linha do `validation-log.md` de
  `f4c83bdf`). Pré-revisado pelo planejador: testes 66 OK, `back-stats-harness` 48 casos, `msvc-check` 0; rodou no log
  real `9dfea432` (janela 50..70 s achada sozinha). Item 7 (`buffer downloads queued`) parado sem causa certa.
- Revert `124190ac` (`EDEN_UBO_KEEP_COMPUTE`, mecânico, `10.97`): `gpu-written-lists-harness` OK, `msvc-check` 0.
  Pré-revisão do planejador: exato (nenhum commit no meio tocou os arquivos; diferença contra `b01522b9^` vazia).
- Spans de draw por thread (`0c986ff8..6370dc6a`, contrato, relato `critical-path-study.md` 10.96, desenho 10.95). Resíduo
  declarado: contadores de download de tabela (`vk_graphics_pipeline.cpp:967`) que a metade de `R` pode tocar.
  Pré-revisão do planejador: coletor por thread (`span_collector`, `RenderSpans`) e soma relaxada da `R` corretos por
  leitura. [D] proposto: `draw_stats.table_downloads` é `u64` comum de `E` e sobe também em `:2060`/`:2269`; se essas
  rodarem na metade de `R`, é corrida num contador de diagnóstico (5.2), sem efeito em imagem ou quadro.
- Divisão do `untracked` do `EDEN_REPORT_VERSION_READ` (`a4493213`, experimento atrás de chave, relato 10.98).
- `never stamped` contra `evicted` no `REPORT_VERSION_READ` (experimento, `10.100`).
- Tabela de versões com 65.536 slots (experimento, `10.102`).
- Revert do `EDEN_REPORT_VERSION_READ` (mecânico, `10.104`); os três itens do experimento acima saem com ele.
  Pré-revisão do planejador: sem sobra do experimento em `src`/`tools`; as três linhas que o revert volta
  (`if (macro_query_reads_stale)` ×2, `case RV::CarriedKind::Query`, a string de formato e a linha do `stats-sites`)
  são iguais às de antes de `a945ef7c`; o resto da diferença nesses arquivos é dos spans (`0c986ff8`, `6370dc6a`).
