# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: parecer `32.17` do revisor registrado — diff de `PD2-E5-T1/A1/A2` (`10e9c77`) e desenho `32.16` (`PD2-E5-S1` e `PD2-E5-H1`) **aprovados** (0 `[B]`, 5 `[D]`). `S1` e `H1` já enfileirados em `docs/inbox/coder.md` (com `H1-D1` incorporado ao contrato).
- Próximo passo: codador implementa `PD2-E5-S1` e `PD2-E5-H1` (2 commits) e manda o diff ao revisor; depois avaliar anel 128/256 (item 6) e receber a rodada Windows (Lote A + T1/A1/A2 + S1/H1, C-00 sem stats).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.16–32.17: desenho aprovado e parecer de `S1` e `H1` (e aprovação de `T1/A1/A2`).
- `inbox/coder.md`: pedido aberto de `PD2-E5-S1` e `PD2-E5-H1`.
- `windows-pending.md`: Lote A + T1/A1/A2 no MSVC, C-00 sem stats no Zelda, A/Bs de `pin`/`inline`, FE/Bananza e Nsight `capture_compat=on`.

## 3. Aguardando validação
`windows-pending.md`: Lote A + T1/A1/A2 no MSVC; Zelda C-00 sem stats (base e combo) + A/Bs isolados de `pin` e `inline`; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: `PD2-E5-S1` e `PD2-E5-H1` · `inbox/coder.md`.
- Para revisor: caixa vazia (`inbox/reviewer.md`; aguarda diff de `S1` e `H1`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
