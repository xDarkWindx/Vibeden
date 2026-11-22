# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1 (`32.87`), Bloco Crítico 2 (`32.102`), `LW-2b` (`4850e0a7`) e `FM-1` (`3392ab8c`, `32.104`):** **100% aprovados** → prontos para build/A/B Windows (`windows-pending.md`).
- **Bloco Crítico 4 (`QC-1`, `32.111`):** `BC4-B3` e `BC4-B4` **fechados**; resta só **`BC4-B5`** (tardio: evitar `OperationList{}` temporário sob `guard` em `PullSpareOperations` para MSVC Debug `_ITERATOR_DEBUG_LEVEL=2`, usando `swap` direto entre vetores já construídos). `inbox/reviewer.md` limpa.
- **Bloco Crítico 3 (`BC-U2`) + Bloco Crítico 4 (`TC-M1`):** micro-delta **`BC3-B7`** (2 sítios + CRLF `texture_cache.h`) + **`BC4-B1`** (capacidade geométrica `<= 64 KiB`, `32.109`) em curso com o codador (`inbox/coder.md`; relato reservado em `32.110`).
- Próximo passo: receber `32.110`, enviar ao revisor e despachar micro-delta **`BC4-B5`** (1 commit de ~5 linhas em `fence_manager.h`) ao codador (ou rodar `BC4-B5` em paralelo, pois não conflita com `32.110`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.109–32.111 e `inbox/coder.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Blocos 1, 2, `LW-2b` e `FM-1`** aprovados; `QC-1`, `BC-U2` e `TC-M1` fecham após `32.110` e `BC4-B5`; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Micro-delta `BC3-B7` + `BC4-B1` (2 commits)** · `inbox/coder.md` (fila seguinte: micro-delta `BC4-B5` de `QC-1`).
- Para revisor: nenhum (`inbox/reviewer.md` limpa após `32.111`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h` (`59c30638` converteu para LF; restauração pedida no Commit 1 de `32.110`).
- Rótulo reservado em `draw-path-plan.md`: `32.110` (micro-delta `BC3-B7` + `BC4-B1`).
