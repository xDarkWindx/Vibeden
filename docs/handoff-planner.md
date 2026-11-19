# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: **todo o lote está aprovado pelo revisor** até `bf4244e` (`0 [B]` abertos; último delta `PD2-E5-B3/B4'` aprovado em `draw-path-plan.md` 32.9 com 5 `[D]`, incluindo `E5-D5` a vigiar pelo alarme `samples drains in a posted packet` no Windows). Caixas de codador e revisor vazias.
- Próximo passo: rodada Windows em `bf4244e`+ (`render_thread=verify/on`, `pin`, `inline`, FE `acquire_answer=verify`, Bananza, PGO MSVC) e captura multi-frame da piscada no Ocarina via Launch em `vibeden-cli.exe` com `EDEN_POLICY=capture_compat=on`; depois analisar os logs e decidir a próxima frente de FPS ou imagem.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `windows-pending.md`: bateria Windows em `bf4244e`+ e captura da piscada no Ocarina.
- `draw-path-plan.md` 32.9: parecer final do lote (`E5-D5` e alarmes a conferir no Windows).
- `measurement.md` 5–5.1: uso de `capture_compat=on` no Nsight Graphics.

## 3. Aguardando validação
`windows-pending.md`: Zelda (`render_thread=verify/on`, `samples drains in a posted packet` = 0, A/Bs isolados de `pin` e `inline`), FE `acquire_answer=verify`, Bananza nos padrões novos, PGO MSVC e captura Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: nada em aberto (`inbox/coder.md` vazio).
- Para revisor: nada em aberto (`inbox/reviewer.md` vazio).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- No Windows, conferir no log de `render_thread=on` se `samples drains in a posted packet` fica em `0` (cobre a hipótese `E5-D5` de `draw-path-plan.md` 32.9).
