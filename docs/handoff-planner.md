# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: `PD2-E5-S1` (`66cbd7a`) e `PD2-E5-H1` (`127f916`) entregues pelo codador (`32.18`, 420 casos O2/ASan+UBSan, TSan limpo, 12/12 mutantes mortos, `msvc-check` 0 achados) e já na caixa do revisor (`inbox/reviewer.md`).
- Próximo passo: rodada Windows do pacote acumulado (**Lote A + T1 + A1 + A2 + S1 + H1**) sem stats (base e combo) + 1 partida com stats (ACR por modo + `R busy` vs `db6007d`), e revisão do diff de `S1`/`H1` pelo revisor; depois decidir item 6 (anel 128/256) e próximo corte pelo novo perfil.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.16–32.18: desenho aprovado, parecer e relato de entrega de `S1` e `H1`.
- `inbox/reviewer.md`: pedido aberto do diff de `PD2-E5-S1` e `PD2-E5-H1`.
- `windows-pending.md`: Lote A + T1/A1/A2/S1/H1 no MSVC, C-00 sem stats no Zelda, A/Bs de `pin`/`inline`, FE/Bananza e Nsight `capture_compat=on`.

## 3. Aguardando validação
`windows-pending.md`: Lote A + T1/A1/A2/S1/H1 no MSVC; Zelda C-00 sem stats (base e combo) + 1 partida com stats (ACR + `R busy`) + A/Bs isolados de `pin` e `inline`; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: caixa vazia (`inbox/coder.md`).
- Para revisor: diff de `PD2-E5-S1` (`66cbd7a`) e `PD2-E5-H1` (`127f916`) · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
