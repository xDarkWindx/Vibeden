# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: Lote A (A1–A6) **aprovado** pelo revisor (`47e1440b`, 0 `[B]`); leitura do perfil `db6007d` corrigida (`7e9cd753`, overhead real de `render_thread=on` ~38% com ~5,6% no lock do `StagingBufferPool`). Desenho fechado dos 3 primeiros itens da nova ordem em `docs/draw-path-plan.md` 32.11 (`PD2-E5-T1` `FlushDeferredClear` 3ª thread, `PD2-E5-A1` contador ACR por modo, `PD2-E5-A2` caminho rápido ACR não-condicional) e enfileirado para revisão de desenho em `docs/inbox/reviewer.md`.
- Próximo passo: revisor aprova o desenho `32.11`; depois planejador enfileira no `inbox/coder.md`; próximos na fila de `render_thread=on` são lock do `StagingBufferPool` (~5,6% trabalho real) e `CaptureHandles` por geração de página.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.10–32.11: releitura corrigida do perfil `db6007d` e desenho de `PD2-E5-T1`, `A1`, `A2`.
- `inbox/reviewer.md`: pedido de revisão de desenho `32.11`.
- `windows-pending.md`: build do Lote A, C-00 sem stats no Zelda, A/Bs de `pin`/`inline`, FE/Bananza e Nsight `capture_compat=on`.

## 3. Aguardando validação
`windows-pending.md`: Lote A no MSVC; Zelda C-00 sem stats (base e combo) + A/Bs isolados de `pin` e `inline`; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para revisor: revisão do desenho `32.11` (`PD2-E5-T1`, `PD2-E5-A1`, `PD2-E5-A2`) · `inbox/reviewer.md`.
- Para codador: caixa vazia (`inbox/coder.md`; entra após aprovação de `32.11`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS); stats apenas na partida de diagnóstico.
