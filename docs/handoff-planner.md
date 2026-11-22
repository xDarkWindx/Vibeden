# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) → pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** `RT-M1` **aprovado** (`8c6d838f`, `32.98`); **micro-delta `BC2-B6`+`BC2-D3`** entregue (`8d67976e`, relato `32.101` em `e5275aa3`; conferência superficial limpa) → enviado ao revisor (`inbox/reviewer.md`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** **despachado ao codador** (`inbox/coder.md`, 3 commits sobre `e5275aa3`, pelo desenho `32.89`+`32.92`+`32.94`, aprovado `32.95`, com `BC3-D15`, `BC3-D17` e retirada de `BC3-D11`/`D16`; relato reservado em `32.97`).
- **Bloco Crítico 4 (`QC-1` + `TC-M1`):** desenho **aprovado e fechado** (`32.96` + `32.99` + `32.100`, incorporando `BC4-D1`..`D4`); na fila do codador após o Bloco 3.
- Próximo passo: receber aprovação final do Bloco Crítico 2 (`8d67976e`) do revisor e entrega do Bloco Crítico 3 (`32.97`) do codador.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.96–32.101, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; **Bloco Crítico 2 (`8d67976e`)** entra assim que o revisor aprovar `32.101`; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 3 (3 commits: `LW-2b`, `FM-1`, `BC-U2`)** · `inbox/coder.md` (fila seguinte: Bloco 4 `QC-1`+`TC-M1`).
- Para revisor: **Diff do micro-delta `BC2-B6`+`BC2-D3` (`8d67976e`, `32.101`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo reservado em `draw-path-plan.md`: `32.97` (Bloco Crítico 3).
