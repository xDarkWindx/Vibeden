# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1 (`32.87`), Bloco Crítico 2 (`32.102`), `LW-2b` (`4850e0a7`) e `FM-1` (`3392ab8c`, `32.104`):** **100% aprovados** → prontos para build/A/B Windows (`windows-pending.md`).
- **Bloco Crítico 4 (`QC-1`):** delta `abade68e` (`BC4-B3`/`BC4-B4`, relato `32.108` em `d0d09c1`) → enviado ao revisor (`inbox/reviewer.md`).
- **Bloco Crítico 3 (`BC-U2`) + Bloco Crítico 4 (`TC-M1`):** `BC4-B2` fechado e `BC4-D5` conferido (`32.109`); micro-delta final (**`BC3-B7`** 2 sítios restantes + restauração de CRLF em `texture_cache.h`, e **`BC4-B1`** teto de capacidade geométrica `<= 64 KiB`, 2 commits sobre `ee9614b`) **despachado ao codador** (`inbox/coder.md`; relato reservado em `32.110`).
- Próximo passo: receber aprovação do delta `QC-1` (`abade68e`) e entrega do micro-delta `32.110` para fechar 100% dos Blocos 1–4.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.107–32.109, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Blocos 1, 2, `LW-2b` e `FM-1`** aprovados; `QC-1`, `BC-U2` e `TC-M1` fecham após revisão de `abade68e` e micro-delta `32.110`; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Micro-delta final `BC3-B7` (2 sítios + CRLF) + `BC4-B1` (capacidade geométrica) — 2 commits** · `inbox/coder.md`.
- Para revisor: **Diff do delta `QC-1` (`abade68e`, `32.108`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h` (`59c30638` converteu para LF; restauração pedida no Commit 1 de `32.110`).
- Rótulo reservado em `draw-path-plan.md`: `32.110` (micro-delta `BC3-B7` + `BC4-B1`).
