# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Medido Lote 2 (`2736e86b`, `32.35`): `BC-G1` ganhou `-0,37 ms/f` (`verify=0`); `BC-U1` regrediu `+1,90 ms/f` (`stage buffers 7,8→12,3%`, L2 + cópia dupla; `verify` lia WC).
- Fechado **desenho `32.36` — Lote 3** (ataca os `~11,6 ms/f` de overhead que `render_thread=on` injeta em `E`): `BC-U1-R` (revert padrão para `off`), `PD2-E5-G1` (`GuardStreamWrite` 1-página + `AllQuiet` para `381k/s`), `PD2-E5-I2` (`InvalidateGPUCache` sem `CatchUpRender` vazio para `1.920/s`), `PD2-E5-S2` (`SamplesPostBudget` com rollover de `tail` para `1.769/s`). Já na caixa do revisor (`inbox/reviewer.md`).
- Próximo passo: parecer do revisor sobre `32.36` → codador → 1 rebuild Windows.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.35–32.36: medição do Lote 2 e desenho fechado do Lote 3.
- `inbox/reviewer.md`: pedido aberto de revisão do desenho `32.36`.

## 3. Aguardando validação
`windows-pending.md`: 1 rebuild após o Lote 3 (`32.36`); FE `acquire_answer=verify`; Bananza; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: caixa vazia (`inbox/coder.md`).
- Para revisor: desenho **`32.36`** (Lote 3) · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
