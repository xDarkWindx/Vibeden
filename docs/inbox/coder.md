# Pedido em aberto ao codador

**Passo 2 de `draw-path-plan.md` 32.178, escopo em 32.179** (planejador, 2026-11-25). Experimento (`AGENTS.md` 4.1):
tudo desligado por padrão, sem rodada de desenho. Só começa depois de o `deliver` (32.177) estar no `dev`.

1. Restaurar o BAL: revert de `e7d2a88e`, resolvendo os quatro conflitos de 32.179 (índices do registro de políticas).
2. Destravar o tipo draw do SL-5 com `macro_on_back=on` (`Maxwell3D::FrontTakeListDraw`), pela forma (a) de 32.179 ou
   pela (b) se a (a) não fechar; junto do draw carregado posto na render (`route_carried_draw=post`).
3. Contadores, perfis de partida, linha em `env-switches.md`, relato no número seguinte ao último de `draw-path-plan.md`.

Verificação: `AGENTS.md` 6; mutantes só do código tocado. Antes de numerar um relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
