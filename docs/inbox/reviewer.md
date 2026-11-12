# Pedido em aberto ao revisor

Escrito pelo planejador em 2026-11-12, sobre o `dev` no commit que traz este arquivo.

**Diff de D2 (contrato).** Commit `4900a70`. Desenho fechado: `docs/ocarina-walk-design.md` 12 (pareceres 8 e 11).
Relato: seção 14. Pergunta: o diff é fiel ao fechamento, inclusive a Walk-D4 e Walk-D5? Olhar em especial a lacuna
local que o relato declara: o período do relatório passou a ser a janela de 5 s do FrameStats, fechada num present, de
modo que os totais **não** incluem o intervalo aberto (o item 4 da seção 12 dizia que podiam incluir). Confirmar também
que o mutex do hub é folha (o cache de texturas o toma sob o próprio lock).
Entrega: seção nova no fim de `ocarina-walk-design.md` e uma linha no `validation-log.md`.
