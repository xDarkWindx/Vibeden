# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1 (`32.87`), Bloco Crítico 2 (`32.102`), `LW-2b` (`4850e0a7`) e `FM-1` (`3392ab8c`, `32.104`):** **100% aprovados** → prontos para build/A/B Windows (`windows-pending.md`).
- **Bloco Crítico 3 (`BC-U2`) + Bloco Crítico 4 (`TC-M1`):** micro-delta **`BC3-B7`** (`ab6dd49`, CRLF restaurado em `texture_cache.h` verificado) + **`BC4-B1`** (`df7e877`, relato `32.110` em `f125765`) → enviado ao revisor (`inbox/reviewer.md`).
- **Bloco Crítico 4 (`QC-1`, `32.111`):** `BC4-B3`/`B4` fechados; micro-delta final **`BC4-B5`** (1 commit sobre `f125765`, `swap` direto sem `OperationList{}` sob `guard`) **despachado ao codador** (`inbox/coder.md`; relato reservado em `32.112`).
- Próximo passo: receber aprovação de `32.110` e entrega/aprovação de `BC4-B5` (`32.112`) para fechar **100% dos Blocos Críticos 1–4** para build e A/B no Windows!
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.109–32.111, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Blocos 1, 2, `LW-2b` e `FM-1`** aprovados; `BC-U2`, `TC-M1` e `QC-1` fecham após parecer de `32.110` e `BC4-B5`; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Micro-delta final `BC4-B5` (`QC-1`, 1 commit)** · `inbox/coder.md`.
- Para revisor: **Diff do micro-delta `BC3-B7` + `BC4-B1` (`ab6dd49`, `df7e877`, `32.110`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h` (restaurado em `ab6dd49`).
- Rótulo reservado em `draw-path-plan.md`: `32.112` (micro-delta `BC4-B5`).
