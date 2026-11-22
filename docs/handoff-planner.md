# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Blocos Críticos 1, 2, 3 e `TC-M1` (Bloco 4): 100% aprovados** (`32.87`, `32.102`, `32.104`, `32.113`) → prontos para build/A/B Windows (`windows-pending.md`).
- **Bloco Crítico 4 (`QC-1`, `32.111`):** `BC4-B3`/`B4` fechados; micro-delta final **`BC4-B5`** (1 commit sobre `f125765`, `swap` direto sem `OperationList{}` sob `guard`) em curso com o codador (`inbox/coder.md`; relato reservado em `32.112`).
- Próximo passo: receber `BC4-B5` (`32.112`), enviar ao revisor e fechar **100% dos Blocos Críticos 1–4** para build e A/B no Windows!
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.111–32.113 e `inbox/coder.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Blocos 1, 2, 3 e `TC-M1`** 100% aprovados; `QC-1` entra assim que `BC4-B5` fechar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Micro-delta final `BC4-B5` (`QC-1`, 1 commit)** · `inbox/coder.md`.
- Para revisor: nenhum (`inbox/reviewer.md` limpa após `32.113`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h` (restaurado em `ab6dd49`).
- Rótulo reservado em `draw-path-plan.md`: `32.112` (micro-delta `BC4-B5`).
