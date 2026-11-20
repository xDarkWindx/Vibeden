# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: **Lote 1 completo** entregue pelo codador (`367c74af..f72a7618`, 5 commits: `C3-E1`, `C3-E2`, `PD2-E5-M1`, `PD2-E5-B5`, `PD2-E5-D1`; relato `32.24`, 432 casos O2/ASan/TSan, 173/173 mutantes mortos, `msvc-check` 0 achados) e já na caixa do revisor (`inbox/reviewer.md`).
- Próximo passo: revisão do diff do Lote 1 pelo revisor + build e rodada Windows (base sem stats, base `acquire_answer=verify`, combo `render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale` sem stats e com stats) para conferir drains `< 1.000/s`, `memory flush + ReleaseFences < 3k/s`, `Park < 12%`, imagem e contadores que decidem o Bloco 3.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.20–32.24: desenho aprovado, deltas, parecer e relato de entrega do Lote 1.
- `inbox/reviewer.md`: pedido aberto de revisão do diff do Lote 1 (`367c74af..954f3059`).
- `ConversaDefinitiva.md`: linha do tempo medida de E (`382d561`), Rodada 4 e critério de pronto do Lote 1.

## 3. Aguardando validação
`windows-pending.md`: build e rodada Windows do Lote 1 (`f72a7618`+); Fritchii v6.2 sem patches de título (referência de teto); FE `acquire_answer=verify`; Bananza; PGO MSVC; Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: caixa vazia (`inbox/coder.md`).
- Para revisor: diff do **Lote 1** (`367c74af..954f3059`) · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
