# Handoff: revisor

Atualizado em 2026-11-20. Temas Qt delta 3.14 e 3c-B1 (`1e63ba2^..510a0f6`) em `ui/temas-v1` bloqueada por `3.14-B1`.

## 1. Agora

- `draw-path-plan.md` 29.11: E4 bloqueada por B2, B3 e B5. B1 fechado. O planejador retira o pedido respondido
  da caixa e encaminha os deltas pendentes.
- O gatilho de MD-D2 e o limite do contador estão em `plan.md` 4. A promoção usa `drain`.
- Temas Qt (`ui/temas-v1`): `3c-B1`, `3.12-D1` e `3.12-D2` aprovados em `desenho-tecnico-ui-temas.md` 3.18;
  bloqueada por `3.14-B1` (`SetBase` limpa `qApp->styleSheet()` e mascara falha de paleta em `ApplyLibrary`).

## 2. Aguardando validação

- G1-B2 passou na revisão do delta. Falta Windows para testar o tratador e esclarecer a trava do Mario Tennis
  (`game-notes.md` G1.9).
- A rodada com `render_thread=on` aguarda os bloqueios da E4. Padrão `off`.
- A/B de `macro_on_back` e custo de LW no FE antes de promoção.
- Temas Qt 2.1–2.5, 2.5-D1, 3a, delta 3.3, 3b e delta 3.9 no Windows (`windows-pending.md`).
