# Pedidos em aberto ao revisor

Escrito pelo planejador em 2026-11-12, sobre o `dev` no commit que traz este arquivo. Pedidos independentes.

**1. Diff de P-1, D1 e D3 (contrato; D1 e D3 localizadas).** Commits `356f8d6` (P-1), `503ce37` (D1) e `efd0c3a` (D3).
Desenho fechado: `docs/ocarina-walk-design.md` 9.1 a 9.3 (pareceres do desenho nas seções 8 e 11). Relato: seção 13 do
mesmo doc. Pergunta: o diff é fiel ao fechamento, inclusive às deixas Walk-D1 a D3 e às lacunas locais que o relato
declara (a classe `GpuTimestampSession` no lugar dos atômicos soltos; o ponto em que D1 conta; `Sparse` no lugar de
`UnwrittenSparse`)? Harnesses e mutações já rodaram (relato e `validation-log.md`): confira as contagens, não repita
sem motivo. Entrega: parecer como seção nova no fim de `ocarina-walk-design.md` e uma linha no `validation-log.md`.

**2. Delta de S13d-B1 (desenho).** Leia `docs/native-shader-gaps.md` S13.40 (seu parecer) e S13.41 (delta: resolução de
elemento nulo na tabela em buffer por uma função pura, na ordem do registro único; as deixas D1 a D3 decididas; a ordem
dos três commits). Pergunta: fecha B1? Alcance: só o bloqueante e o que a correção toca. Entrega: parecer curto como
S13.42 e uma linha no `validation-log.md`.

**3. Diff de D2 (contrato).** Commit `4900a70`. Desenho fechado: `docs/ocarina-walk-design.md` 12 (pareceres 8 e 11).
Relato: seção 14. Pergunta: o diff é fiel ao fechamento, inclusive a Walk-D4 e Walk-D5? Olhar em especial a lacuna
local que o relato declara: o período do relatório passou a ser a janela de 5 s do FrameStats, fechada num present, de
modo que os totais **não** incluem o intervalo aberto (o item 4 da seção 12 dizia que podiam incluir). Confirmar também
que o mutex do hub é folha (o cache de texturas o toma sob o próprio lock). Pode ir no mesmo parecer do pedido 1.
Entrega: seção nova no fim de `ocarina-walk-design.md` e uma linha no `validation-log.md`.
