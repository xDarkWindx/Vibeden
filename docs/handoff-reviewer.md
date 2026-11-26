# Handoff: revisor

Atualizado em 2026-11-25. Parecer 3.30 de Temas Qt no commit deste handoff, em `ui/temas-v1`.

## 1. Agora

- `draw-path-plan.md` 29.11: E4 bloqueada por B2, B3 e B5. B1 fechado. O planejador retira o pedido respondido
  da caixa e encaminha os deltas pendentes.
- O gatilho de MD-D2 e o limite do contador estão em `plan.md` 4. A promoção usa `drain`.
- Temas Qt (`ui/temas-v1`): 3.22 segue bloqueada por `3.22-B1`. B2 e B3 fechados, D1 incorporado
  (`desenho-tecnico-ui-temas.md` 3.27 e 3.30). O planejador lê o parecer e revê o pedido diante da
  reincidência de B1.

## 2. Aguardando validação

- G1-B2 passou na revisão do delta. Falta Windows para testar o tratador e esclarecer a trava do Mario Tennis
  (`game-notes.md` G1.9).
- A rodada com `render_thread=on` aguarda os bloqueios da E4. Padrão `off`.
- A/B de `macro_on_back` e custo de LW no FE antes de promoção.
- Temas Qt 2.1–2.5, 2.5-D1, 3a, delta 3.3, 3b, delta 3.9, 3c e delta 3.14 no Windows (`windows-pending.md`).
