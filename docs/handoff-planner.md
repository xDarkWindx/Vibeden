# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1 (`32.87`), Bloco Crítico 2 (`32.102`), `LW-2b` (`4850e0a7`) e `FM-1` (`3392ab8c`, `32.104`):** **100% aprovados** → prontos para build/A/B Windows (`windows-pending.md`).
- **Bloco Crítico 3 (`BC-U2`, `32.104`) + Bloco Crítico 4 (`TC-M1`, `32.105`):** delta final (**`BC3-B7`** + **`BC4-B1`/`BC4-B2`/`BC4-D5`**, 2 commits sobre `82a3008`) **despachado ao codador** (`inbox/coder.md`; relato reservado em `32.106`).
- **Bloco Crítico 4 (`QC-1`, `ddd21ab`, `32.103`):** entregue (`docs_check`/`code_index` limpos, 11/11 mutantes `qc1-*` + TSan) → enviado ao revisor (`inbox/reviewer.md`).
- Próximo passo: receber parecer de `QC-1` do revisor e entrega do delta final `BC3-B7`+`BC4-B1`/`B2` (`32.106`) do codador para fechar 100% dos Blocos 1–4 rumo ao build Windows.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.103–32.105, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Blocos 1, 2, `LW-2b` e `FM-1`** aprovados; `BC-U2`, `TC-M1` e `QC-1` fecham após `32.106` e parecer de `QC-1`; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Delta final `BC3-B7` (`BC-U2`) + `BC4-B1`/`BC4-B2`/`BC4-D5` (`TC-M1`) — 2 commits** · `inbox/coder.md`.
- Para revisor: **Diff de `QC-1` (`ddd21ab`, `32.103`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo reservado em `draw-path-plan.md`: `32.106` (delta final `BC3-B7` + `BC4-B1`/`B2`/`D5`).
