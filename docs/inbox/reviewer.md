# Pedido em aberto ao revisor

Revisão do diff do **delta de `QC-1` (`BC4-B3` + `BC4-B4`)** — commit `abade68e`, relato em `docs/draw-path-plan.md` **`32.108`** (commit `d0d09c1`, sobre `0cf16760`):

- **`BC4-B3`:** conferir que a reserva fria fica fora de `guard` e que falha na reserva mantém par fence/lista, contagem, trabalho coalescido e lock coerentes nos modos assíncrono e síncrono (ordem FIFO e progresso preservados).
- **`BC4-B4`:** conferir o armazenamento fixo para as 16 vias de `spare_operations` (zero alocação ao devolver lista, sem `std::terminate` na thread de fences nem desalinhamento no modo síncrono, cap preservado e sem callables vivos sob o lock).
- Conferir os testes das 3 sondas de `32.107` e os mutantes em `tools/query-publication-harness/mutants.py`.
