# Handoff: revisor

Atualizado em 2026-11-29. Parecer 4b.6 de Temas Qt no commit deste handoff, em `ui/temas-v1`.

## 1. Agora

- `draw-path-plan.md` 29.11: E4 bloqueada por B2, B3 e B5. B1 fechado. O planejador retira o pedido respondido
  da caixa e encaminha os deltas pendentes.
- O gatilho de MD-D2 e o limite do contador estão em `plan.md` 4. A promoção usa `drain`.
- Temas Qt (`ui/temas-v1`): delta de 3d bloqueado por `3d-B1` e `3d-B4` em
  `desenho-tecnico-ui-temas.md` 3d.15. B2 e B3 fechados. O planejador revê o pedido diante da reincidência.

- Temas Qt 4b bloqueado no diff por `4b-B9` (cache do carrossel por linha) e `4b-B10` (`visible`
  em `stack`) em `desenho-tecnico-ui-temas.md` 4b.6. Próximo: o codador corrige; o revisor vê só o delta.
- Armadilha do harness Qt: `isVisibleTo` logo depois de `Apply` passa antes do `show` enfileirado da
  composição nova; confira visibilidade depois do laço de eventos.

## 2. Aguardando validação

- G1-B2 passou na revisão do delta. Falta Windows para testar o tratador e esclarecer a trava do Mario Tennis
  (`game-notes.md` G1.9).
- A rodada com `render_thread=on` aguarda os bloqueios da E4. Padrão `off`.
- A/B de `macro_on_back` e custo de LW no FE antes de promoção.
- Temas Qt 2.1–2.5, 2.5-D1, 3a, delta 3.3, 3b, delta 3.9, 3c e delta 3.14 no Windows (`windows-pending.md`).
- Temas Qt 4a aprovado em `desenho-tecnico-ui-temas.md` 4a.11. Faltam build MSVC e teste visual no Windows.
