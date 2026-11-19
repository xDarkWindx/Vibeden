# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: os 3 deltas `[B]` (`C3-B3`, `PD2-E4e-B1`+`D1`, `PD2-E5-B1`/`B2` + `ResetCounter`) foram entregues pelo codador até `332ea06f`. Fechado desenho curto da política L4 `capture_compat=off|on` (`docs/measurement.md` 5) para destravar captura multi-frame no Nsight Graphics (investigação da piscada no Ocarina) e enfileirado em `docs/inbox/coder.md`.
- Próximo passo: codador implementa `capture_compat=off|on`; usuário testa `332ea06f` no Windows (Zelda `render_thread=on` sem o gargalo de `ResetCounter`) e usa `capture_compat=on` no `vibeden-cli.exe` via Launch do Nsight; depois deltas voltam ao revisor.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `measurement.md` 5: desenho curto fechado de `capture_compat=off|on`.
- `inbox/coder.md`: pedido de `capture_compat=off|on`.
- `draw-path-plan.md` 30.10, 31.4, 32.4: entregas dos 3 deltas `[B]`.

## 3. Aguardando validação
`windows-pending.md`. Próxima rodada: Zelda `332ea06f` (`render_thread=on` + `pin` + `inline`), FE `acquire_answer=verify`, Bananza nos padrões novos, e captura Nsight com `capture_compat=on` após entrega.

## 4. Passagens em aberto
- Para codador: política `capture_compat=off|on` · `inbox/coder.md`.
- Para revisor: nada na caixa ainda (os 3 deltas `[B]` em `332ea06f` podem voltar em lote junto com `capture_compat`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- No Nsight Graphics, usar sempre **Launch** em `vibeden-cli.exe` (evita D3D9/ANGLE do Qt) e desmarcar *"Coherent Memory Write Watches"*.
