# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) → pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** `RT-M1` **aprovado** (`8c6d838f`, `32.98`); **micro-delta `BC2-B6`+`BC2-D3`** (`MarkAsWritten` → `DoNothing` + teste/mutante + guarda nulo em `SyncValues`, `32.98`/`32.100`) **despachado ao codador** (`inbox/coder.md`, 1 commit sobre `1a7170e`; relato reservado em `32.101`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** desenho aprovado (`32.95`; `BC3-D11`/`D16` retirados em `32.98`); na fila do codador imediatamente após `BC2-B6` (relato reservado em `32.97`).
- **Bloco Crítico 4 (`QC-1` + `TC-M1`):** desenho **aprovado e fechado** (`32.96` + `32.99` + `32.100`, incorporando `BC4-D1`..`D4`); na fila do codador após o Bloco 3.
- Próximo passo: receber entrega do micro-delta `BC2-B6` (`32.101`), enviar ao revisor e despachar o Bloco Crítico 3 (`32.95`) ao codador.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.96–32.100 e `inbox/coder.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; **Bloco Crítico 2** entra após aprovação do micro-delta `BC2-B6`; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Micro-delta `BC2-B6`+`BC2-D3` (1 commit)** · `inbox/coder.md` (fila seguinte: Bloco 3 `LW-2b`+`FM-1`+`BC-U2`, depois Bloco 4 `QC-1`+`TC-M1`).
- Para revisor: nenhum (`inbox/reviewer.md` limpa após `32.98`/`32.99`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulos reservados em `draw-path-plan.md`: `32.101` (micro-delta `BC2-B6`), `32.97` (Bloco Crítico 3).
