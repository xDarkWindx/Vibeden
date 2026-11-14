# Pedido em aberto ao codador

**Um pedido; R1-B2 e S16-B2 já foram entregues (`architecture-plan.md` 12.9, `native-shader-gaps.md` S16.52): resta Stats-B1 (planejador, 2026-11-14).** O pedido anterior
(7.9-B9 e S16-B1) foi entregue e fechado pelo revisor; o histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: R1-B2, S16-B2 e Stats-B1, deltas dos bloqueantes do parecer estrutural.
Classe: localizada, porque os mecanismos estão decididos; duas são ferramentas de prova (não são mecânicas: podem esconder falha) e a terceira muda o relatório de estatísticas sem mudar thread nem dono.
Especificação: `docs/architecture-plan.md` 12.8 (R1-B2), `docs/native-shader-gaps.md` S16.51 (S16-B2), `docs/back-thread-split-plan.md` 3.25 (Stats-B1).
Não fazer: nada além do que as três seções pedem; Cache-B1 (fica no backlog, 12.8); refazer provas ou impressões digitais guardadas.
Onde trabalhar: worktree próprio, branch criado do `dev`; um commit por bloqueante, mais o do relato. O planejador lê e integra.
Pare: no fim da entrega; ou antes, pelas condições "Pare se" das seções ou por lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2 de `docs/handoff-template.md`: relato logo depois de cada fechamento (12.9, S16.52, 3.26) e uma linha por item no `docs/history/validation-log.md`.
```
