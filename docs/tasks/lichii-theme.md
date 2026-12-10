# Tema Lichii só com arquivos externos (revisão)

Pedido: reproduzir o visual do launcher Lichii (`zortos293/lichii` `faafd6d7`) só com um pacote em
`dist/themes/lichii/`, adaptando o formato de tema onde faltava. Escopo: tela inicial + janela de ajustes.

## Estado

- Pacote `dist/themes/lichii` (interface + biblioteca; `SOURCES.md` com origens e licenças). Conferido no PC AMD
  com build MSVC: barra superior sem moldura (arrastar, botões, bordas), filtro de plataforma, busca com ícone e
  "Ctrl F", hero (chip, tempo jogado, título Cal Sans, Play, menu do jogo, ícone quando falta arte), cabeçalho com
  ordenação e tamanho de cartão, grade de ícones com anel e brilho, janela de ajustes cobrindo a janela (barra
  lateral, busca, categorias com ícone e cor, cabeçalho; OK/Cancel/"Library" aplicam como antes).
- Vocabulário novo (contrato do formato; `THEMES.md`, schema e harness): `style.sheet`/`sheetTokens`, nó
  `gradient`, `dragWindow`, `nativeFrame`, `settings` (camada UI), `cardLook`, `actions` `dropdown`/`buttonLabel`/
  `buttonIcon`, `search` `placeholder`/`icon`/`shortcutHint`, `text` `text`/`suffix`/`fallback`/`format:
  duration`/`platform`/`gameCount`, `image` `opacity`/`transition`/`whenMissing`; 17 comandos (`game-menu`,
  `sort-default`, `platform-*`, `card-size-*`, `window-*`, `menu-*`).
- Medido: nada (UI do lançador; sem caminho quente de jogo). `nativeFrame` não troca a moldura com jogo rodando.

## Para o revisor

- Classe: contrato (formato de tema) + localizada (`ConfigureDialog::ApplyThemeLook`, `GameList` ordenação/
  plataforma/escala, `GameListSearchField::ApplyThemeLook`).
- Verificado: `theme-manifest-harness` 899 asserções (47 novas; mutações das regras novas mortas: 10 do leitor,
  4 da folha), `schema_check` 730 casos com o `theme.json` do Lichii, `qt-library-harness` 18 casos (4210 asserções a 100%, 4227 a 150%; o caso "o leitor aceita todo ID" pegou `CommandIds` com 34 posições para 33 IDs, corrigido em `281e6844`). Sem teste Qt novo para `whenMissing` nem para `ConfigureDialog::ApplyThemeLook` (conferidos só no PC).
- Lacunas conhecidas (não portadas): modo claro do Lichii (as opções não alcançam os ícones dos nós nem os da
  janela de ajustes); "Everyday/Advanced" e as linhas curadas com descrição da janela de ajustes do Lichii (aqui
  são as páginas do `ConfigureDialog` estilizadas pela folha); a ordenação não é salva entre sessões.
