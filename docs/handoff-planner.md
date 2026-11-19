# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: revisor aprovou o delta `14.4` do Lote A (`db6007dc`, 0 `[B]`), liberando `docs/inbox/coder.md` para o codador. Rodada Windows `db6007d` (Zelda sacada, `draw-path-plan.md` 32.10) analisada: base `22,34 FPS`, combo `on+pin+inline` `20,53 FPS` (+1,26 FPS vs `19e4854`), `resets posted 53k/s`, `samples drains=0` (`E5-D5` limpo), `counter reads=0/s`; achou **26.006/s** restantes em `CatchUpSite::Query` (próximo gargalo de `render_thread=on`: `AccelerateConditionalRendering`/queries) e `FlushDeferredClear` por 3ª thread (`CPUCore_3`/`EmuControlThread`).
- Próximo passo: codador executa Lote A (`inbox/coder.md`); em paralelo, planejador pode desenhar a redução dos 26k/s de `CatchUpSite::Query` + guarda de `FlushDeferredClear` se o usuário quiser seguir em `render_thread=on`, ou A/Bs isolados de `pin` e `inline` no Windows.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.10: análise da rodada `db6007d` (26k/s `Query` catch-ups + `FlushDeferredClear` 3ª thread).
- `architecture-plan.md` 14.1–14.5 e `inbox/coder.md`: Lote A aprovado e liberado ao codador.
- `windows-pending.md`: A/Bs isolados de `pin`/`inline`, FE `acquire_answer=verify`, Bananza e Nsight `capture_compat=on`.

## 3. Aguardando validação
`windows-pending.md`: A/Bs isolados de `gpu_thread_placement=pin` e `guest_counter_read=inline` (sem `render_thread=on`), FE `acquire_answer=verify`, Bananza nos padrões novos, PGO MSVC e captura Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: Lote A de estabilidade (A1–A6, desenho aprovado em `db6007dc`) · `inbox/coder.md`.
- Para revisor: nada em aberto (`inbox/reviewer.md` vazio).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- No `db6007d`, `render_thread=on` ainda perde para a base só por causa dos 26.006/s `CatchUpSite::Query` (R fica 67,1% ociosa).
