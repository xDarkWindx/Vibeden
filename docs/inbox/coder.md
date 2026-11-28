# Pedido em aberto ao codador

```text
Papel: codador. Traga `ui/temas-v1` na ponta e faça o push nela (não avance `dev`).
Peça: Temas Qt `4b` (widgets visuais, Estúdio, Sala `lounge` e Vitrine). Classe: contrato.
Contrato: `docs/desenho-tecnico-ui-temas.md` 8, desenho fechado `4b.3` (cobre `4b-B1`–`4b-B8`, `4b-D1`, `4b-D2`).
Verificação: `theme-manifest-harness` (+ `schema_check` se disponível + `path_lint`), `qt-library-harness` (100% e 150%) + `qt_lint.py`, mutações temporárias derrubando cada contrato de `4b.3`, `sh tools/msvc-check/run.sh 96b2334` (0 achados), `docs_check.py --check`, `docs_check.py --commits 96b2334..HEAD` e `code_index.py --check`.
Entrega: commits pequenos por subsistema (gramática/folhas, vistas/delegate, carrossel projetivo, pacotes `studio`/`lounge` + `options` + dicas, testes), relato `4b.4` em `docs/desenho-tecnico-ui-temas.md` 8 e linha em `docs/history/validation-log.md`.
```
