# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `0712b59b` · `main` em `85beb24`.

## 1. Agora
- Em curso: nenhum.
- Próximo passo: decidir CL-D9/D10 e emitir o pedido ao codador pelo fechamento 15.25 · quem: planejador.
- Depois, em ordem: caixa 38 (`tools/docs-check`), depois diffs da rodada de velocidade; pedidos pelo planejador.
- Bloqueio: nenhum no desenho; implementação e aceite do consumidor `cut` continuam devidos (CL-B5).

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.26: parecer da caixa 41 e alcance da aprovação.
- `gpu-produced-data-plan.md` 15.25: fechamento vigente, inclusive decisão do usuário sobre CL-B8.
- `history/gpu-produced-data-plan-record.md` 15.21 e 15.24: achados e sondagens anteriores.

## 3. Aguardando validação
Fonte única: `windows-pending.md`; aceite do delta em 15.25.

## 4. Passagens em aberto
- Planejador: CL-D9 (alcance do contador) e CL-D10 (custo comum/segundo bitmap), em 15.26; não voltam como desenho.

## 5. Decisões vigentes
- Padrão `off` desde `ba89719`; só o aceite de 15.25 permite voltar a `cut`.
- CL-B6 e CL-B8 fechados no desenho; conferir a implementação completa no diff.
- Download sozinho e CPU writes não apagam proveniência; sincronização por uso cobre a marca escrita em toda política.
- Revisor commita só documentos; nenhum código do delta implementado nesta revisão.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.

## 7. Retirado
nenhum.

## 8. Armadilhas desta tarefa
- Zero no contador de entradas só no alcance não exclui bytes ignorados em uma entrada positiva.
- `cut`/`off` no mesmo build não mede o custo de uma regra nova que vale para ambos.
