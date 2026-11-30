# Pedido em aberto ao codador

```text
Papel: codador. Branch `ui/temas-v1` (push nela). Classe: localizada. Primeira fatia da entrega 5 (Aparência), para o
usuário ver Estúdio e Sala na build; a tela de Aparência completa continua na entrega 5.
1. Persistência da escolha: `UISettings::values.appearance_choice` guarda JSON (`theme/choice.cpp` `FormatChoice`), mas
   `Config::ReadStringSetting` apaga todo `"` (`frontend_common/config.cpp:806,817`), troca `\` por `/` na escrita e `//`
   por `/`: a escolha nunca volta após reiniciar. Trocar o formato salvo por um que sobreviva a essas transformações
   (sem `"`, `\`, `//`), versionado; valor antigo ou inválido: linha de log e Clássico (como hoje). Não mexer no
   `Config` comum.
2. Seletor no menu View, ao lado de "Reload Theme": submenus "Interface Theme" e "Library Theme", um item marcável por
   pacote do catálogo que declara a camada (nome do manifesto), o atual marcado; escolher aplica pelo `ThemeHost`
   (`Preview` + `Commit`, que já persiste pelo `Committed`); falha mantém a escolha anterior e mostra o aviso que já
   existe. Recarregar o catálogo refaz os submenus. Zero `if` por ID; textos traduzíveis.
Verificação: caso que faz ida e volta da escolha (com opções e variante) pelas transformações do `Config`, e caso do
menu (lista, marca, troca, falha preservando a escolha) no `qt-library-harness` a 100% e 150%; mutações dos casos
novos; `sh tools/qt-check/run.sh 2bdde8c`; `sh tools/msvc-check/run.sh 2bdde8c` (0 achados); docs checks.
Entrega: commits pequenos; linha em `docs/history/validation-log.md`; relato curto ao planejador (não escreva seção
nova em `desenho-tecnico-ui-temas.md`: está no teto).
```
