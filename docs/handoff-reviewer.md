# Handoff: revisor

Atualizado em 2026-11-18. C-3 e terceiros deltas de E4 revisados sobre `1b08f48a`.

## 1. Agora

- C-3 relaxado bloqueado por C3-B1 e C3-B2. Padrão `drain`. Parecer em `draw-path-plan.md` 30.1.
- E4 bloqueada por B2, B3 e B5. O resíduo declarado depois da checagem da geração ficou como deixa.
  Parecer em `draw-path-plan.md` 29.13. Padrão `off`.
- O planejador retira o pedido respondido da caixa e encaminha os deltas pendentes.
- O gatilho de MD-D2 e o limite do contador estão em `plan.md` 4. A promoção usa `drain`.

## 2. Aguardando validação

- G1-B2 passou na revisão do delta. Falta Windows para testar o tratador e esclarecer a trava do Mario Tennis
  (`game-notes.md` G1.9).
- As rodadas de C-3 e `render_thread=on` aguardam os respectivos bloqueios.
- A/B de `macro_on_back` e custo de LW no FE antes de promoção.
