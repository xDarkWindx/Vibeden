# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: revisor respondeu todo o lote (`2f86d883`). **Aprovados:** `capture_compat` (`measurement.md` 5.1), `C3-B3` (30.11), `PD2-E4e-B1` (31.5), `PD2-E5-B1` (32.5). Único bloqueante restante: `PD2-E5-B3` + `PD2-E5-B4'` (32.6), conferidos no código, fechados em `draw-path-plan.md` 32.7 (`TryReserveDraw` + folga de `packets` em clear/draw/reset) e enfileirados em `docs/inbox/coder.md`.
- Próximo passo: codador entrega `PD2-E5-B3/B4'`; volta só esse delta ao revisor; usuário roda a bateria Windows (`render_thread=on` + `pin` + `inline`, FE `acquire_answer=verify`, Bananza, e captura Nsight com `capture_compat=on`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.6–32.7: contra-revisão do revisor e fechamento de `PD2-E5-B3/B4'`.
- `inbox/coder.md`: pedido único do delta `PD2-E5-B3/B4'`.
- `windows-pending.md`: rodada Windows e captura da piscada no Ocarina.

## 3. Aguardando validação
`windows-pending.md`: Zelda (`render_thread=verify/on`, A/Bs isolados de `pin` e `inline`), FE `acquire_answer=verify`, Bananza nos padrões novos, PGO MSVC e captura multi-frame no Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: delta `PD2-E5-B3` + `PD2-E5-B4'` · `inbox/coder.md`.
- Para revisor: nada em aberto (`inbox/reviewer.md` vazio; aguarda só o delta `PD2-E5-B3/B4'`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- `docs/draw-path-plan.md` perto do teto de 64 KiB (arquivar seções fechadas quando passar de ~62 KiB).
