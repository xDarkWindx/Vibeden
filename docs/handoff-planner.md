# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1 (`5e54ce3`, `32.87`) e Bloco Crítico 2 (`86c48b7`, `32.102`):** **100% aprovados** → prontos para build e A/B Windows (`windows-pending.md`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** entregue (`4850e0a7`, `3392ab8c`, `36c4a504`, relato `32.97` em `378379e3`; `docs_check`/`code_index` limpos) → enviado ao revisor (`inbox/reviewer.md`).
- **Bloco Crítico 4 (`QC-1` + `TC-M1`):** **`TC-M1`** entregue em paralelo (`coder-tc-m1` `47a752f3`), integrado sem conflito no `dev` em `ee013c2` e enviado ao revisor (`inbox/reviewer.md`); **`QC-1`** (1 commit restante, `32.96` item 1 + `BC4-D3`/`D4`) **despachado ao codador** (`inbox/coder.md`; relato reservado em `32.103`).
- Próximo passo: receber pareceres do revisor (Bloco 3 + `TC-M1`) e entrega de `QC-1` (`32.103`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.96–32.102, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Blocos Críticos 1 (`53a880fd`) e 2 (`8d67976e`)** 100% aprovados para A/B na sacada; Bloco 3 e `TC-M1` entram após parecer do diff; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **`QC-1` (1 commit restante do Bloco Crítico 4)** · `inbox/coder.md`.
- Para revisor: **Diff do Bloco Crítico 3 (`32.97`) e diff de `TC-M1` (`ee013c2`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo reservado em `draw-path-plan.md`: `32.103` (relato de `QC-1`).
