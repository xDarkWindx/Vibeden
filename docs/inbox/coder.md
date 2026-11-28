# Pedido em aberto ao codador

```text
Papel: codador. Traga `ui/temas-v1` na ponta e faça o push nela (não avance `dev`).
Peça: Temas Qt, delta cirúrgico de `4a` (`4a-B1`, `4a-B3`, `4a-B4`, `4a-B5` e `4a-B7`).
Contrato: `docs/desenho-tecnico-ui-temas.md` 8, fechamento `4a.9` (critérios detalhados em `4a.8`). Classe: contrato.
Verificação: `theme-manifest-harness` (+ `path_lint`), `qt-library-harness` (100% e 150%) + `qt_lint.py`, mutação temporária derrubando cada um dos 5 `[B]`, `sh tools/msvc-check/run.sh c87b428` (0 achados), `docs_check.py --check`, `docs_check.py --commits c87b428..HEAD` e `code_index.py --check`.
Entrega: commits pequenos por item, relato `4a.10` em `docs/desenho-tecnico-ui-temas.md` 8 e linha em `docs/history/validation-log.md`.
```
