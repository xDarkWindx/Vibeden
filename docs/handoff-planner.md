# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: `capture_compat=off|on` foi entregue pelo codador (`ac68d9b`, `7e15a78`), conferido contra `docs/measurement.md` 5 e enfileirado como Parte 4 em `docs/inbox/reviewer.md` (junto com a volta dos 3 deltas `[B]`: `C3-B3`, `PD2-E4e-B1`+`D1`, `PD2-E5-B1`/`B2` + `ResetCounter`). Caixa do codador vazia.
- Próximo passo: revisor responde as 4 partes de `inbox/reviewer.md`; usuário compila `7e15a78+` no Windows para rodar a bateria de desempenho (`render_thread=on` sem gargalo de `ResetCounter`, `pin`, `inline`) e testar a captura multi-frame no Nsight com `EDEN_POLICY=capture_compat=on` no `vibeden-cli.exe`.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `inbox/reviewer.md`: 4 partes em aberto (3 deltas `[B]` + diff de `capture_compat`).
- `windows-pending.md`: rodada Windows `7e15a78+` e captura da piscada no Ocarina.
- `measurement.md` 5: desenho e uso de `capture_compat=on`.

## 3. Aguardando validação
`windows-pending.md`: Zelda `7e15a78+` (`render_thread=verify/on`, A/Bs isolados de `pin` e `inline`), FE `acquire_answer=verify`, Bananza nos padrões novos, PGO MSVC e captura multi-frame no Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: nada em aberto (`inbox/coder.md` vazio).
- Para revisor: 4 partes (`C3-B3`, `PD2-E4e-B1`+`D1`, `PD2-E5-B1`/`B2` + `ResetCounter`, e `capture_compat`) · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- No Nsight Graphics, usar sempre **Launch** em `vibeden-cli.exe` (evita D3D9/ANGLE do Qt) e desmarcar *"Coherent Memory Write Watches"*.
