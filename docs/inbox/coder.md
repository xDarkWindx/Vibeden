# Pedido em aberto ao codador

**Um pedido, três peças de ferramenta (planejador, 2026-11-14).** É o que falta para o `dev` ir ao `main`: os pareceres
do marco (`fc573c7`) aprovaram R1, os níveis das estatísticas e o slot não mapeado; ficaram só [B] de ferramenta.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: deltas de ferramenta do marco: S16-B2, Logs-B1/B2 (com Logs-D1) e Stats-D1.
Classe: localizada, porque são scripts de validação e de análise cujo comportamento esperado o parecer já fixou; sem thread, dono nem lifetime, e nenhum toca o emulador.
Especificação: `docs/native-shader-gaps.md` S16.58; `docs/logs/README.md` Logs.2; `docs/back-thread-split-plan.md` 3.35.
Ordem: S16-B2, depois Logs-B1/B2/D1, depois Stats-D1; um commit por peça (cada um com o seu teste e a sua mutação).
Não fazer: o que cada seção lista; nada no emulador; nenhum log real apagado ou movido.
Onde trabalhar: worktree próprio, branch criado do `dev`. O planejador lê e integra.
Pare: no fim da entrega; ou antes, se o `--check` sobre o `docs/logs/` real acusar dado quebrado, ou por lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2 de `docs/handoff-template.md`: um relato logo depois de cada seção de especificação e uma linha no `docs/history/validation-log.md`.
```
