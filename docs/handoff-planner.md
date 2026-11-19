# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: parecer `14.3` do revisor (`2b8ac665`) sobre o Lote A de estabilidade conferido no código; os 3 `[B]` (`A4-B1`, `A3-B2`, `A6-B3`) foram fechados em `docs/architecture-plan.md` 14.4 (já adotando `A4-D3` e `A2-D1`) e o delta foi enfileirado em `docs/inbox/reviewer.md`. Pedido do codador em `docs/inbox/coder.md` atualizado para citar `14.4` e marcado como retido até o ok do revisor.
- Próximo passo: revisor aprova o delta `14.4`; em seguida codador implementa o Lote A (6 commits pequenos, zero toque em `src/yuzu/`); usuário roda a bateria Windows quando puder compilar.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `architecture-plan.md` 14.3–14.4: parecer do revisor e fechamento dos 3 `[B]` do Lote A.
- `inbox/reviewer.md`: delta de desenho do Lote A.
- `inbox/coder.md`: pedido do Lote A (retido até o ok de `14.4`).

## 3. Aguardando validação
`windows-pending.md`: Zelda (`render_thread=verify/on`, `samples drains in a posted packet` = 0, A/Bs isolados de `pin` e `inline`), FE `acquire_answer=verify`, Bananza nos padrões novos, PGO MSVC e captura Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para revisor: volta do delta de desenho do Lote A (`A4-B1`, `A3-B2`, `A6-B3`) · `inbox/reviewer.md`.
- Para codador: Lote A de estabilidade (retido aguardando ok do revisor em `14.4`) · `inbox/coder.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- `docs/architecture-plan.md` perto do teto de 140 KiB (arquivar seções fechadas quando passar de ~138 KiB).
