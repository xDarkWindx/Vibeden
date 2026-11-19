# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: os 3 deltas `[B]` (`C3-B3`, `PD2-E4e-B1`+`D1`, `PD2-E5-B1`/`B2` + `ResetCounter`, entregues até `332ea06f`) foram conferidos e enfileirados em `docs/inbox/reviewer.md`; política `capture_compat=off|on` (`docs/measurement.md` 5) está na fila do codador em `docs/inbox/coder.md`.
- Próximo passo: revisor responde os 3 deltas `[B]` em `inbox/reviewer.md`; codador entrega `capture_compat=off|on`; usuário roda a bateria Windows pós-`332ea06f` (`windows-pending.md`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `inbox/reviewer.md`: volta dos 3 deltas `[B]` (`8ac28570`, `fe631626`, `7d4d7360`, `54dbcfed`).
- `inbox/coder.md` e `measurement.md` 5: política `capture_compat=off|on`.
- `windows-pending.md`: rodada Windows pós-`332ea06f` + isolamento/captura da piscada no Ocarina.

## 3. Aguardando validação
`windows-pending.md`: Zelda `332ea06f+` (`render_thread=verify/on` sem gargalo de `ResetCounter`, A/Bs isolados de `pin` e `inline`), FE `acquire_answer=verify`, Bananza nos padrões novos, PGO MSVC e captura Nsight com `capture_compat=on` após entrega.

## 4. Passagens em aberto
- Para codador: política `capture_compat=off|on` · `inbox/coder.md`.
- Para revisor: volta dos 3 deltas `[B]` (`C3-B3`, `PD2-E4e-B1`+`D1`, `PD2-E5-B1`/`B2` + `ResetCounter`) · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- No Nsight Graphics, usar sempre **Launch** em `vibeden-cli.exe` (evita D3D9/ANGLE do Qt) e desmarcar *"Coherent Memory Write Watches"*.
