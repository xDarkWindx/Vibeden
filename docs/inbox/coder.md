# Pedido em aberto ao codador

**Um pedido, dois deltas de bloqueante do revisor (planejador, 2026-11-14).** O pedido anterior desta caixa (HMMA por
software na AMD) foi entregue e aceito (`hmma-design.md`, Pedido AMD.2); o histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: 7.9-B9 e S16-B1, deltas dos bloqueantes do parecer de 2026-11-14.
Classe: localizada, porque as duas são correções pequenas com decisão técnica já tomada; a primeira muda a saída da tradução, a segunda é script de prova (não é mecânica: pode esconder falha).
Especificação: `docs/gpu-contract-inventory.md` 7.9.54 (7.9-B9) e `docs/native-shader-gaps.md` S16.48 (S16-B1).
Não fazer: nada além do que as duas seções pedem; não refazer provas guardadas; não tocar a branch `refactor-lowering` nem o `tempo`; push no `dev`.
Onde trabalhar: worktree próprio, branch `coder/b9-b1` criado do `dev`; um commit por bloqueante (mais o de relato). O planejador lê e integra.
Pare: no fim da entrega; ou antes, pelas condições "Pare se" das duas seções ou por lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2 de `docs/handoff-template.md`: relato 7.9.55 em `gpu-contract-inventory.md` e S16.49 em `native-shader-gaps.md`, e uma linha por item no `docs/history/validation-log.md`.
```
