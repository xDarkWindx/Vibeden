# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1 — delta entregue (`966163a`, relato `32.84`):** 2 commits de código (`2c320df8` `BC1-B4`, `c61e87b0` `BC1-B5`/`BC1-D11`/`BC1-D12`), 472 casos (`O2`/`TSan`/`ASan+UBSan`), 47/47 mutantes derrubados, `msvc-check` 9/9 (0 achados). Encaminhado ao revisor em `docs/inbox/reviewer.md`.
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** desenho **100% aprovado** (`32.73`, `32.82`, `666d4d1`, 0 `[B]`); entra em `docs/inbox/coder.md` assim que o revisor aprovar o delta do Bloco Crítico 1.
- Próximo passo: receber parecer do revisor sobre `32.84` (`81d1568..c61e87b0`) e, com CB1 aprovado, despachar o Bloco Crítico 2 ao codador (e liberar o A/B do CB1 no Windows).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.69, 32.81–32.84 e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: A/B do Bloco Crítico 1 na sacada assim que `32.84` for aprovado; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Revisão de diff do delta do Bloco Crítico 1 (`2c320df8`, `c61e87b0`, `draw-path-plan.md` 32.84)** · `inbox/reviewer.md`.
- Para codador: nenhuma (aguarda fechamento de `32.84` para despachar o Bloco Crítico 2 aprovado).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico; A/B separa Bloco 1 (antes vs Bloco 1) e depois Bloco 1 vs Blocos 1+2.
