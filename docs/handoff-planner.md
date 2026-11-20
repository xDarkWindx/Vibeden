# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: diff do **Lote 1** aprovado (`32.25`), mas `[B]` tardio `Lote1-B1` (hang no boot: `OnPoll` devolvia `Wait` para `AcquireEqual`) e premissa `C3-E2` derrubada (`32.27`: os ~1.650/s drains são `AcquireEqual` de **report 3D**; `D1` provou `BackLoopImpl` dormindo `169,4 ms/s` esperando o front).
- Fechado desenho **`32.28`** (`Lote1-B1` + `C3-E3` anotar `ReportSemaphore` 3D no front) e enviado ao revisor (`inbox/reviewer.md`).
- Próximo passo: parecer do revisor sobre `32.28` → implementação pelo codador → 1 rebuild Windows (`play`, `verify`, `base` e `combo` com/sem stats).
- Bloqueio: `Lote1-B1` aberto no `dev` até `32.28` entrar.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.25–32.28: parecer do Lote 1, causa do `Lote1-B1`, retirada da premissa do `C3-E2`, e desenho `32.28`.
- `inbox/reviewer.md`: pedido aberto de revisão do desenho `32.28` (`Lote1-B1` + `C3-E3`).

## 3. Aguardando validação
`windows-pending.md`: rebuild Windows após `Lote1-B1` + `C3-E3` (`32.28`); Fritchii v6.2 sem patches de título; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: caixa vazia (`inbox/coder.md`).
- Para revisor: desenho **`32.28`** (`Lote1-B1` + `C3-E3`) · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
