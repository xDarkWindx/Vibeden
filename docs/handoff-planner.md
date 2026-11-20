# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: **Lote 1** 100% aprovado (`32.23`, 0 `[B]`); por decisão do usuário (opção B, pacote completo), os **5 itens** (`C3-E1`, `C3-E2`, `PD2-E5-M1`, `PD2-E5-B5`, `PD2-E5-D1`) foram enfileirados em `docs/inbox/coder.md` (incluindo fechamentos `32.22` e `[D]` de `32.21`/`32.23`).
- Próximo passo: codador entrega os 5 commits + relato `32.24` e manda o diff ao revisor; depois build único no Windows medindo base (`acquire_answer=noted` + `verify`) e combo (`render_thread=on, pin, inline, macro_query_reads=stale`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.20–32.23: desenho aprovado do Lote 1, fechamento dos deltas e parecer final.
- `inbox/coder.md`: pedido completo dos 5 itens do Lote 1 ao codador.
- `ConversaDefinitiva.md`: linha do tempo medida de E (`382d561`), Rodada 4 e critério de pronto do Lote 1.

## 3. Aguardando validação
`windows-pending.md`: Fritchii v6.2 sem patches de título (referência de teto); build do Lote 1 assim que entregue; FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: **Lote 1 completo** (`C3-E1`, `C3-E2`, `PD2-E5-M1`, `PD2-E5-B5`, `PD2-E5-D1`) · `inbox/coder.md`.
- Para revisor: caixa vazia (`inbox/reviewer.md`; aguarda diff do Lote 1).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
