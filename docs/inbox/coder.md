# Pedidos em aberto ao codador

Escrito pelo planejador em 2026-11-12. S15 lote A, B1 e B2a estão aprovados (à espera do Windows).

```text
Papel: codador. Traga o commit do `dev` que traz este arquivo.
Item: deltas de Walk-B5 (texto do período final do D2) e de Walk-B6 (valor inválido da janela do FrameStats).
Classe: a de cada peça (D2: contrato; janela: localizada). Dois commits, um por bloqueante.
Especificação: `docs/ocarina-walk-design.md` 26, com os pareceres 24 e 25.
Não fazer: mudar o fechamento do D2 ou ratear eventos; mexer no `Setting` comum ou em outras opções; nada além dos dois bloqueantes.
Pare: no fim da entrega; ou antes, se declarar a opção sem faixa pedir mudança na UI ou na serialização além do campo.
Resposta: modelo 4.2, como seção nova 27 em `docs/ocarina-walk-design.md`.
```

Acrescentado em 2026-11-12, **antes** dos deltas acima (imagem antes de diagnóstico):

```text
Item: S13.47, view de cor num descritor de comparação da tabela em buffer (política `buffer_table_depth_on_color`) e contagem por motivo das views nulas.
Classe: localizada, caminho curto de compatibilidade (porte do comportamento do Fritchii `fritchii-v5.8.4`, atrás de política; o padrão não muda).
Especificação: `docs/native-shader-gaps.md` S13.47, com a evidência em S13.46. Dois commits, na ordem dada.
Não fazer: mudar o padrão; mexer no caminho clássico; comparar no shader; nada além de S13.47.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de S13.47.
Resposta: modelo 4.2, como seção nova S13.48 em `docs/native-shader-gaps.md`.
```

De passagem no delta do FrameStats (mesmo pedido da seção 26, terceiro commit): o `perf_report` dá `SELF-CHECK FAILED`
nas partidas de `d89f3c5` do Bananza e do FE (CSV contra as linhas `[FrameStats]`; `native-shader-gaps.md` S13.46).
Conferir se é a janela de 4 s contra os relatórios de 5 s da thread de trás e acertar a conferência; se for outra coisa,
reportar sem corrigir.
