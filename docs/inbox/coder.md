# Pedido em aberto ao codador

```text
Papel: codador. Trabalhe na branch `ui/temas-v1`, na ponta.
Peça: Temas Qt, entrega `4a` (manifesto 4.0 com `options` ordenadas e breakpoints por proporção, política `4.0e`, recuperação por camada, `MediaProvider` assíncrono com limites/cache e origem codificada no modelo sem miniatura prematura).
Desenho fechado: `desenho-tecnico-ui-temas.md` 8, "4a.3" (critérios de desenho em `4a.2`, no registro; contexto em `4.0`–`4.0e` e seção 10).
Commits pequenos e compiláveis (um efeito cada): (1) `Manifest`/`ThemeChoice` (`4a-B1`/`4a-B2`) + `theme-v1.schema.json`; (2) política `4.0e` (`4a-B3`) + recuperação por camada e avisos no catálogo (`4a-B4`); (3) `LibraryMetadata` + `GameListItemPath` com origem codificada/`DecorationRole` lazy (`4a-B7`); (4) `MediaProvider` assíncrono com efeitos, `accentFrom` 4.5:1 e limites (`4a-B5`/`4a-B6`/`4a-D1`); (5) testes em `theme-manifest-harness` e `qt-library-harness`.
Rodar: `theme-manifest-harness` (com `path_lint`), `qt-library-harness` (100% e 150%, com `qt_lint.py`), mutações dos itens, `msvc-check`, `docs_check.py --check`, `code_index.py --check`.
Resposta: relato `4a.4` em `desenho-tecnico-ui-temas.md` 8 (modelo 4.2) e a linha do `validation-log.md`.
```
