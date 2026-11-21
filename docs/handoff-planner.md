# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** `BC1-B4`, `BC1-D11` e `BC1-D12` **fechados** em `32.85` (`acfaf46`). Restou 1 micro-borda em **`BC1-B5`** (`FlushRegion` com `macro_query_reads=stale` retorna `StaleHit` antes de checar `fatal_halt`), despachada em 1 commit ao codador em `docs/inbox/coder.md`.
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** desenho **100% aprovado** (`32.73`, `32.82`, `666d4d1`, 0 `[B]`); entra em `docs/inbox/coder.md` logo após `BC1-B5` fechar.
- Próximo passo: receber entrega do micro-delta `BC1-B5` (`32.86`), enviar ao revisor para fechar CB1, e em seguida despachar o Bloco Crítico 2 ao codador.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.81–32.85 e `inbox/coder.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: A/B do Bloco Crítico 1 na sacada assim que `BC1-B5` fechar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Micro-delta final de `BC1-B5` (1 commit: `FlushRegion` / `DecideMacroQueryRead` sob `macro_query_reads=stale`)** · `inbox/coder.md`.
- Para revisor: nenhuma (aguarda entrega de `32.86`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico; A/B separa Bloco 1 (antes vs Bloco 1) e depois Bloco 1 vs Blocos 1+2.
