# Pedido em aberto ao revisor

Três peças, numa rodada (2026-11-12; um parecer por peça; o planejador leu os relatos, não repetiu nada):

1. **S13.47** (`88ccf5f`, `b9867e4`; relato `native-shader-gaps.md` S13.48; pedido S13.47). Localizada, com política.
   Conferir: a contagem por motivo e o aviso por combinação; a política e as obrigações de 4.1 no modo `bind`; que o
   padrão não mudou. A rodada do Windows já aconteceu (S13.49): `bind` não muda a imagem e os contadores ficam em zero;
   isso não é motivo para bloquear, a política fica como experimento.
2. **Delta de Walk-B5** (`56da84c`) e **delta de Walk-B6** (`3012c31`): relato `ocarina-walk-design.md` 27; pedido na
   seção 26. Só os dois bloqueantes.

3. **Desenho curto do B3** (`native-shader-gaps.md` S15.17), uma rodada, [B] e [D]. O que mais interessa: se "braço de
   tipo `F32` depois de despir os casts" é estreito o bastante (há valor `F32` que possa ser handle?); se a aceitação
   deve ficar atrás de política ou basta o contador; se o sal precisa subir; e a exigência de conferir o layout das
   tabelas de `BRX` na sonda antes de o T3 valer. É o item com mais chance de trazer as sombras: **este primeiro**.
