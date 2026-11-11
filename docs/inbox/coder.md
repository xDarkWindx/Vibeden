# Pedido em aberto ao codador

Escrito pelo planejador em 2026-11-11.

```text
Papel: codador. Traga o commit do `dev` que traz este arquivo.
Item: 7.11-B4, staging de entrada de `RefreshContents` reciclável antes do uso pela GPU.
Classe: contrato, porque muda o lifetime do staging de todos os envios desse ponto (correção de um [B] do diff).
Especificação: `gpu-contract-inventory.md` 7.11.14 (o bloqueante e o "fecha quando") e 7.11.15 ("Decisão sobre o parecer").
Não fazer: mudar o `StagingBufferPool` ou o fluxo; 7.11-D6 (o `Flush` fica); 7.11-D7 (adiado); nada além do ponto de `RefreshContents` e do teste.
Pare: no fim da entrega; ou antes, se a devolução adiada não couber em algum caminho de saída sem mudar dono ou thread.
Resposta: modelo 4.2, com o teste que falha sem a proteção e o `msvc-check`.
```
