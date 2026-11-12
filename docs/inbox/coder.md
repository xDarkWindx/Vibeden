# Pedidos em aberto ao codador

Escrito pelo planejador em 2026-11-12. D4 e D5 foram entregues e estão com o revisor. Dois itens, nesta ordem.
Papel: codador. Traga o commit do `dev` que traz este arquivo.

```text
Item: S15 B3, handle de textura por `Phi` com um braço de ponto flutuante (os programas que amostram a sombra do Ocarina).
Classe: contrato (muda o que o rastreador de handles aceita, num caminho comum), com mitigação declarada atrás de política.
Especificação: `docs/native-shader-gaps.md` S15.21 (desenho fechado), com o levantamento em S15.17 e o parecer S15.19. Três commits, na ordem dada; o primeiro é a ferramenta e tem um "pare" próprio.
Não fazer: aceitar produtor fora da lista fechada; consertar a prova de alcance; mexer em `Find`/`FindRaw`; nada além de S15.21.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de S15.21.
Resposta: modelo 4.2, como seção nova S15.23 em `docs/native-shader-gaps.md`.
```

```text
Item: S15 B2b, segundo modo do lowering (barreira como no-op) para o programa que o modelo de tokens recusa.
Classe: contrato, com mitigação declarada atrás de política.
Especificação: `docs/native-shader-gaps.md` S15.22 (desenho fechado), com S15.16, S15.18 e o parecer S15.20. Cinco commits, na ordem dada. Protótipo de partida: `tempo-s15b2b` `e135888`.
Não fazer: abrir o segundo modo para outras recusas; larguras 1 e 3 do `LDC`; mexer no primeiro modo; nada além de S15.22.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de S15.22.
Resposta: modelo 4.2, como seção nova S15.24 em `docs/native-shader-gaps.md`.
```
