# Pedido em aberto ao codador

Escrito pelo planejador em 2026-11-11.

```text
Papel: codador. Traga `da18b12` do `dev`.
Item: 7.11, passo 1: decodificar e recomprimir ASTC na GPU.
Classe: contrato, porque muda o caminho de envio do cache de texturas (dono e lifetime de um recurso novo do runtime).
Especificação: `gpu-contract-inventory.md` 7.11.12; oráculo do teste em 7.11.7 com a propriedade 5 de 7.11.9.
Não fazer: varredura de opacidade, envio por camada, mudança no `astc_decoder.comp` além do destino, teto de temporários em voo, caso AMD (7.11-D5); nada além do que a seção pede.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de 7.11.12 ou em lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2.
```
