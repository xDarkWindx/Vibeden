# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1 — micro-delta final `BC1-B5` entregue (`53a880f`, relato `32.86` em `155d1e9`):** `DecideMacroQueryRead` + `FlushRegion` bloqueiam `StaleHit` após `fatal_halt` (473 casos `O2`/`TSan`/`ASan+UBSan`, 18/18 mutantes derrubados, `msvc-check` 3/3 limpo). Encaminhado ao revisor em `docs/inbox/reviewer.md`.
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** desenho **100% aprovado** (`32.73`, `32.82`, `666d4d1`, 0 `[B]`); pronto para despachar ao codador assim que o revisor fechar `BC1-B5` (`32.86`).
- Próximo passo: receber aprovação final do Bloco Crítico 1 pelo revisor e imediatamente despachar o Bloco Crítico 2 ao codador (além de liberar o A/B do CB1 no Windows).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.81–32.86 e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: A/B do Bloco Crítico 1 na sacada assim que `32.86` for aprovado; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Revisão de diff do micro-delta final de `BC1-B5` (`53a880fd`, `draw-path-plan.md` 32.86)** · `inbox/reviewer.md`.
- Para codador: nenhuma (aguarda fechamento de `32.86` para despachar o Bloco Crítico 2 aprovado).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico; A/B separa Bloco 1 (antes vs Bloco 1) e depois Bloco 1 vs Blocos 1+2.
