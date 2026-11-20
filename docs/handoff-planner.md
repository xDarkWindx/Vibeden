# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: desenho **`32.28`** (`Lote1-B1` + `C3-E3` report 3D no front) **aprovado** pelo revisor (`32.29`, 0 `[B]`, 3 `[D]`) e enfileirado ao codador em `inbox/coder.md` (incluindo os 2 contadores baratos `C3-E3-D1`/`D2` sob `BackStats::Enabled()`).
- Próximo passo: entrega do codador → revisão do diff pelo revisor → 1 rebuild Windows (`play`, `verify`, `base` e `combo` com/sem stats).
- Bloqueio: `Lote1-B1` aberto no `dev` até os 2 commits entrarem.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.27–32.29: causa do `Lote1-B1`, desenho `32.28` e parecer `32.29`.
- `inbox/coder.md`: pedido aberto dos 2 commits (`Lote1-B1` e `C3-E3`).

## 3. Aguardando validação
`windows-pending.md`: rebuild Windows após `Lote1-B1` + `C3-E3` (`32.28`); Fritchii v6.2 sem patches de título; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: **`Lote1-B1` + `C3-E3`** (`32.28`, com `C3-E3-D1`/`D2`) · `inbox/coder.md`.
- Para revisor: caixa vazia (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
