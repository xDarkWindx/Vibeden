# Pedido em aberto ao revisor

Um pedido (2026-11-12, planejador). As quatro peças anteriores (Perf-B1, B5, delta do B4, passos 1 a 3 do B4) voltaram
aprovadas em `26a7352` (`perf-ledger.md` 3 item 9; `native-shader-gaps.md` S15.39 a S15.41).

1. **`tools/logs-index/logs_index.py`, revisão de lote (classe mecânica; nunca passou pelo revisor):** `c070aad`
   (criação), `91f9bc5`, `ddd714c`, `e9b815f` e a parte de `logs_index.py` em `bc77d94` e `8c7948b`. O que conferir: que
   cada regra de `docs/logs/README.md` dita como falha seja de fato falha no `--check` (e as de aviso, aviso); que nada seja
   aceito em silêncio (`AGENTS.md` 5.1: arquivo quebrado, duplicata, pasta sem linha, partida que nenhum doc cita); que os
   números do `INDEX.md` saiam do log e não de nome de arquivo. Relatos de execução na `validation-log.md`, linhas
   "(docs e ferramenta)" de 2026-11-12. Sem pressa.

2. **Diff de rotina do B4 (planejador, 2026-11-12):** `7713e3e` (S15-D18: o helper `RequireTokenRefusal` de
   `native_shader.cpp` também tinha as duas mensagens fixas, não só o comentário) e `10f0c48` (B4 passo 4, convergência
   das saídas). Relatos em `native-shader-gaps.md` S15.42 e S15.43.

3. **B4, desenho de execução dos passos 5 a 8 (planejador, 2026-11-12):** `native-shader-gaps.md` S15.44. Detalha S15.37 para o
   codador e traz seis mudanças de desempenho em relação à referência (P1 a P6), cada uma com a medida que mostra o
   efeito. Perguntas no fim da seção. Este é o que destrava o codador; os itens 1 e 2 não têm pressa.

4. **CQ2 e CQ1, redesenhos de desempenho (planejador, 2026-11-12):** `gpu-contract-inventory.md` 7.9.35 (o binding de storage
   guarda a chave e o resultado em vez de recalcular por draw; localizada) e 7.10.34 (o alarme de faixa descartada sem
   trava e sem conferir duas vezes a mesma lista; contrato, por causa das threads). Levantamento e medida do perfil em
   `perf-ledger.md` 9. Podem ir ao codador no mesmo lote do B4.
   Acréscimo: `perf-ledger.md` 9.1 (o caminho quente inteiro) traz CQ4 (`IsRegionGpuModified`: 830 mil consultas/s, 98,6%
   negativas, numa árvore) e CQ2b (a regra do CQ2 para uniform, vértice e índice). CQ4 e CQ1b propõem a mesma estrutura (mapa
   de páginas na frente de um conjunto exato): vale olhar se o desenho do CQ1 deve nascer como essa classe comum. Os
   desenhos de CQ4 e CQ2b vêm depois do parecer de CQ1 e CQ2.
   **Atenção no CQ2:** o item 11 de `perf-ledger.md` 6 (Fritchii `19c35831`, memo de binding de constant e storage) é o
   mesmo mecanismo e o rascunho não o leu (nota no começo de 7.9.35). O planejador completa a leitura; o parecer pode
   esperar por ela.
