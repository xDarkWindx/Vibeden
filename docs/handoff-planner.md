# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Medido e documentado (`32.31`–`32.32`, `46b9b80d` + Fritchii `ONEF=0`): Base+`pin` = **24,06 FPS** (`Back 32,6 ms`, `-8,3%` `µs/draw`); Combo+`M1+B5` = **25 FPS** (`39,6 ms`, `memory flush` `17.383→103/s`, `E caught R up` `-79%`, imagem limpa, `R` 65% ocioso, `E` `~30,5 ms` e `memory invalidate` `1.940/s`); Fritchii `ONEF=0` = **41 FPS** (`Back 23,0 ms`).
- Desenho **`32.30`** + diff `46b9b80d..af5076fb` **aprovados** pelo revisor (`32.31`, 0 `[B]`, 4 `[D]`); aceito `PD2-E5-I1-D1` (pular `I1`). **`BC-U1` + `BC-G1`** já enfileirados ao codador (`inbox/coder.md`).
- Próximo passo: entrega de `BC-U1` + `BC-G1` pelo codador → revisão do diff → 1 rebuild Windows; em paralelo, desenhar o corte de `MemoryInvalidate` (`1.940/s`, 78% do `park sleep`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.30–32.32: desenho do Lote 2, parecer aprovado (`32.31`) e evidências `46b9b80d` (`32.32`).
- `inbox/coder.md`: pedido aberto de `BC-U1` + `BC-G1`.

## 3. Aguardando validação
`windows-pending.md`: 1 rebuild após `BC-U1` + `BC-G1` (`32.30`); FE `acquire_answer=verify`; Bananza; PGO/Clang Windows; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **`BC-U1` + `BC-G1`** (`32.30`, aprovado em `32.31`) · `inbox/coder.md`.
- Para revisor: caixa vazia (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
