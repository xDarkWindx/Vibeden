# Handoff: revisor

Atualizado em 2026-11-18. Fila revisada sobre `339bbb63`.

## 1. Agora

- E4 bloqueada em `render_thread=on`. Os cinco critérios de fechamento estão em `draw-path-plan.md` 29.7.
- O planejador retira da caixa o pedido respondido e encaminha os deltas de E4.
- O gatilho de MD-D2 e o limite do contador estão em `plan.md` 4. A promoção usa `drain`.

## 2. Aguardando validação

- G1-B2 passou na revisão do delta. Falta Windows para testar o tratador e esclarecer a trava do Mario Tennis
  (`game-notes.md` G1.9).
- A partida do lote com `render_thread=on` aguarda os deltas de E4. Padrão `off`.
- A/B de `macro_on_back` e custo de LW no FE antes de promoção.
