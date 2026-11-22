# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) → pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** entregue (`8c6d838f` + `e5037e25`, relato `32.88` em `2b4b3299`); conferência superficial limpa (`GpuModified` em `E` confirmado para `BC3-D16`, `docs_check`/`code_index` limpos) → enviado ao revisor para revisão de diff (`inbox/reviewer.md`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** desenho aprovado (`32.95`) → **despachado ao codador** (`inbox/coder.md`, 3 commits sobre `2b4b3299`, incluindo `BC3-D15` e `BC3-D17`; relato reservado em `32.97`).
- **Bloco Crítico 4 (`QC-1` + `TC-M1`):** desenho em `draw-path-plan.md` `32.96` aguardando revisão (`inbox/reviewer.md`); entra no codador após o Bloco 3.
- Próximo passo: receber pareceres do revisor (diff do Bloco 2 e desenho do Bloco 4) e entrega do Bloco Crítico 3 (`32.97`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.88–32.96, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; **Bloco Crítico 2 (`e5037e25`)** entra após parecer do diff; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 3 (3 commits: `LW-2b`, `FM-1`, `BC-U2`)** · `inbox/coder.md` (Bloco 4 na fila após `32.97`).
- Para revisor: **Diff do Bloco Crítico 2 (`8c6d838f`, `e5037e25`, `32.88`)** e **Desenho do Bloco Crítico 4 (`QC-1` + `TC-M1`, `32.96`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo `32.97` em `draw-path-plan.md` reservado ao relato do Bloco Crítico 3.
