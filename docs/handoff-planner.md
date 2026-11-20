# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: `32.21` aprovou `C3-E2`, `PD2-E5-B5` e `PD2-E5-D1`; fechei os dois `[B]` (`C3-E1-B1` e `PD2-E5-M1-B1`) em `draw-path-plan.md` **32.22** e enviei somente o delta em `docs/inbox/reviewer.md`.
- Próximo passo: receber aprovação do delta `32.22`, liberar o Lote 1 inteiro (`C3-E1`, `C3-E2`, `M1`, `B5`, `D1`) ao codador (5 commits), e só então pedir 1 build Windows medindo o Lote 1 completo.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.20–32.22: desenho do Lote 1, parecer e fechamento dos deltas `C3-E1-B1`/`PD2-E5-M1-B1`.
- `ConversaDefinitiva.md`: linha do tempo medida de E (`382d561`), Rodada 4 e critério de pronto do Lote 1.
- `inbox/reviewer.md`: pedido de revisão do delta `32.22`.

## 3. Aguardando validação
`windows-pending.md`: Fritchii v6.2 sem patches de título (referência de teto); build do Lote 1 assim que entregue; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: caixa vazia (`inbox/coder.md`; aguarda aprovação do delta `32.22`).
- Para revisor: delta `32.22` (`C3-E1-B1`, `PD2-E5-M1-B1`) · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
