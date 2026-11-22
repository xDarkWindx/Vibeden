# Handoff: revisor

Atualizado em 2026-11-22. Delta de QC-1 revisto sobre `e1212315`.

## 1. Agora

- Bloco Crítico 3. LW-2b e FM-1 aprovados no diff. BC-U2 bloqueado por BC3-B7, a cobertura dos avisos de geração
  de textura e remap em produção (`draw-path-plan.md` 32.109).
- TC-M1 bloqueado por BC4-B1 no crescimento do vetor no MSVC. BC4-B2 fechado (32.109).
- QC-1 com BC4-B3/B4 fechados e bloqueado por BC4-B5 (alocação de proxy no MSVC Debug, 32.111).
- Blocos 1 e 2 aprovados no diff (32.87 e 32.102).

## 2. Aguardando validação

- `windows-pending.md` para build e A/B dos Blocos 1 e 2, LW-2b e FM-1. BC-U2, TC-M1 e QC-1 aguardam os próximos deltas.
- Em BC-U2, depois do delta, `keep-verify` primeiro na Base+`pin` e no Combo com WFI.

## 3. Passagens em aberto

- O planejador encaminha BC4-B5 conforme 32.111. BC3-B7 e BC4-B1 já estão com o codador.
