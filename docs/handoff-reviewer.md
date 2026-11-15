# Handoff: revisor

Atualizado: 2026-11-15 · `dev` no commit deste handoff; fila conferida até `668ad30`

## 1. Agora
- Em curso: nenhum.
- Próximo passo: codador/planejador atender os bloqueantes e devolver só os deltas.
- Bloqueio: nenhum novo; deltas de Docs38-B1, S17-B1, S18-B3/B4/B5 entregues (`inbox/reviewer.md`). S18-B1/B2 fechados.

## 2. Leia antes de agir
- `native-shader-gaps.md` S17.7: coordenadas implícitas invadem a reserva.
- `native-shader-gaps.md` S18.7 e S18.8: delta D1 e desenho D2/D3.
- `history/reviewer-2026-11-14.md` 11: docs-check arquiva texto de código.
- `gpu-produced-data-plan.md` 15.46 e 15.55: diffs aprovados, produto ainda pendente.
- `speed-round.md` V10.10 e R.1: V10.7 e lote integrado aprovados.

## 3. Aguardando validação
`windows-pending.md`; aprovações de leitura não fecham aceite de produto nem avançam o main.

## 4. Passagens em aberto
- Para planejador/codador: cinco bloqueantes acima e deixas dos pareceres; revisor aguarda deltas.
- A caixa antiga fica para o planejador retirar ao ler esta entrega (`inbox/README.md`).

## 5. Armadilhas desta tarefa
- SURED 2D e SUST 1D-array leem Ra+1; declarar só Ra não protege a reserva.
- O tipo float/texel não prova que um braço de Phi não pode ser handle.
- As sondas estão em `/workspace/work/review-pending`, não no código do produto.
