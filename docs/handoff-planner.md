# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: `PD2-E5-T1`, `A1` e `A2` entregues pelo codador (`cf64b4a..10e9c77`, relato `32.15`) e desenho fechado de `PD2-E5-S1` (stream buffer sem lock para E) e `PD2-E5-H1` (`HandleCapture` em arena sem zero-init + zero cópia dupla em R) em `draw-path-plan.md` 32.16. Ambos estão juntos em `docs/inbox/reviewer.md`.
- Próximo passo: receber parecer do revisor (diff de T1+A1+A2 + desenho de S1+H1); aprovado o desenho `32.16`, enfileirar S1+H1 em `docs/inbox/coder.md` e em seguida avaliar anel 128/256 (item 6).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.15–32.16: relato de T1+A1+A2 e desenho fechado de S1+H1.
- `inbox/reviewer.md`: pedido conjunto (Parte 1 diff T1+A1+A2; Parte 2 desenho S1+H1).
- `windows-pending.md`: Lote A no MSVC, C-00 sem stats no Zelda, A/Bs de `pin`/`inline`, FE/Bananza e Nsight `capture_compat=on`.

## 3. Aguardando validação
`windows-pending.md`: Lote A no MSVC; Zelda C-00 sem stats (base e combo) + A/Bs isolados de `pin` e `inline`; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: caixa vazia (`inbox/coder.md`).
- Para revisor: diff `PD2-E5-T1/A1/A2` (`cf64b4a..10e9c77`) + desenho `32.16` de `PD2-E5-S1` e `PD2-E5-H1` · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
