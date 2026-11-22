# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) → pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** `RT-M1` **aprovado** (`8c6d838f`, `32.98`); `PD2-WFI` bloqueado só por **`BC2-B6`** (`MarkAsWritten` → `DoNothing` + teste/mutante; incluir `BC2-D3` nulo em `SyncValues`, `32.100`). Na fila do codador (sem tocar `inbox/coder.md` enquanto o Bloco 3 corre).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** em implementação com o codador (`inbox/coder.md`, 3 commits sobre `2b4b3299`; relato reservado em `32.97`). `BC3-D11`/`BC3-D16` retirados em `32.98`.
- **Bloco Crítico 4 (`QC-1` + `TC-M1`):** desenho **aprovado e fechado** (`32.96` + `32.99` + `32.100`, incorporando `BC4-D1`..`D4`); na fila do codador após o micro-delta `BC2-B6`.
- Próximo passo: receber entrega do Bloco Crítico 3 (`32.97`) e despachar micro-delta `BC2-B6`+`BC2-D3` + Bloco Crítico 4 (ou despachar `BC2-B6` antes se o codador ainda não iniciou o Bloco 3).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.96–32.100 e `inbox/coder.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; **Bloco Crítico 2** entra após micro-delta `BC2-B6`; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 3 (3 commits: `LW-2b`, `FM-1`, `BC-U2`)** · `inbox/coder.md` (fila seguinte: micro-delta `BC2-B6`+`BC2-D3`, depois Bloco 4 `QC-1`+`TC-M1`).
- Para revisor: nenhum (`inbox/reviewer.md` limpa após `32.98`/`32.99`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo `32.97` em `draw-path-plan.md` reservado ao relato do Bloco Crítico 3.
